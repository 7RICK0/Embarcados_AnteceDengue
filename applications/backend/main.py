"""AnteceDengue – backend: ponte MQTT -> SQLite -> API REST/WebSocket.

Uso local:  uvicorn main:app --reload            (IPv6: uvicorn main:app --host ::)
IPv6:       MQTT_HOST pode ser um endereço IPv6 literal (ex.: ::1) ou um nome com registro AAAA.
Variáveis:  MQTT_HOST, MQTT_PORT, MQTT_USER, MQTT_PASS, DB_PATH, RAIN_ALERT_MM, TEMP_ALERT_C
            e as de aviso (Telegram/e-mail) descritas em notify.py. Podem ficar em applications/backend/.env
"""
import asyncio
import json
import os
import socket
import sqlite3
import threading
import time
from contextlib import asynccontextmanager
from pathlib import Path


def _load_env_file(path: Path):
    """Lê CHAVE=valor do .env (fora do git) sem sobrescrever o que já veio do ambiente."""
    if not path.exists():
        return
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            k, v = line.split("=", 1)
            os.environ.setdefault(k.strip(), v.strip().strip('"').strip("'"))


_load_env_file(Path(__file__).parent / ".env")
import notify  # noqa: E402  (depois do .env para enxergar as variáveis)

import paho.mqtt.client as mqtt
from fastapi import FastAPI, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field

MQTT_HOST = os.getenv("MQTT_HOST", "localhost")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_USER = os.getenv("MQTT_USER")
MQTT_PASS = os.getenv("MQTT_PASS")
DB_PATH = os.getenv("DB_PATH", "antecedengue.db")
ROOT = "antecedengue/v1"
RAIN_ALERT_MM = float(os.getenv("RAIN_ALERT_MM", "10"))  # chuva acumulada no intervalo
TEMP_ALERT_C = float(os.getenv("TEMP_ALERT_C", "35"))
FRONTEND = Path(os.getenv("FRONTEND_DIR", Path(__file__).parent.parent / "frontend"))

_db_lock = threading.Lock()
_db = None
_clients: set = set()
_loop = None
_mqtt = None
_status: dict = {}  # station_id -> "online"/"offline"
_rain_alert: dict = {}  # station_id -> limiar de chuva efetivo informado pela placa no ack
_temp_alert: dict = {}  # station_id -> limite de calor (temp_alerta_c) informado pela placa no ack
_sensors: dict = {}  # station_id -> {"dht11": "ok"|"erro", ...} da última telemetria (para eventos de mudança)
_alerting: dict = {}  # station_id -> estava em alerta na leitura anterior (aviso só no começo/fim)
SENSOR_OK = "ok"


def init_db(path=None):
    global _db
    _db = sqlite3.connect(path or DB_PATH, check_same_thread=False)
    _db.row_factory = sqlite3.Row
    _db.executescript(
        """
        CREATE TABLE IF NOT EXISTS telemetry(
          id INTEGER PRIMARY KEY AUTOINCREMENT,
          station_id TEXT NOT NULL, ts INTEGER NOT NULL, recv_ts INTEGER NOT NULL,
          temperature_c REAL, relative_humidity REAL, rainfall_mm REAL,
          battery_voltage REAL, latitude REAL, longitude REAL, alert INTEGER DEFAULT 0);
        CREATE INDEX IF NOT EXISTS ix_tel ON telemetry(station_id, ts);
        CREATE TABLE IF NOT EXISTS events(
          id INTEGER PRIMARY KEY AUTOINCREMENT, ts INTEGER, station_id TEXT, kind TEXT, detail TEXT);
        """
    )
    # colunas novas (estado das peças); ALTER para bancos criados antes desta versão
    cols = {r["name"] for r in _db.execute("PRAGMA table_info(telemetry)")}
    for col, typ in (("sensors", "TEXT"), ("fault", "INTEGER DEFAULT 0"), ("uptime_s", "INTEGER"), ("net", "TEXT")):
        if col not in cols:
            _db.execute(f"ALTER TABLE telemetry ADD COLUMN {col} {typ}")
    _db.commit()
    _rain_alert.clear()
    _temp_alert.clear()
    _sensors.clear()
    _alerting.clear()
    for r in _db.execute("SELECT station_id, detail FROM events WHERE kind='ack' ORDER BY id"):
        learn_rain_alert(r["station_id"], r["detail"])


def learn_rain_alert(station: str, text: str):
    """Guarda o limiar de chuva do ack (firmware: no topo; simulador: em "cfg")."""
    try:
        d = json.loads(text)
    except ValueError:
        return
    if not isinstance(d, dict):
        return
    cfg = d.get("cfg") if isinstance(d.get("cfg"), dict) else d
    v = cfg.get("rain_alert_mm")
    if isinstance(v, (int, float)) and not isinstance(v, bool):
        _rain_alert[station] = float(v)
    t = cfg.get("temp_alerta_c")   # a placa é a fonte dos limites (config.h); TEMP_ALERT_C fica como padrão
    if isinstance(t, (int, float)) and not isinstance(t, bool):
        _temp_alert[station] = float(t)


def compute_alert(d: dict, station: str | None = None) -> list:
    reasons = []
    if (d.get("rainfall_mm") or 0) >= _rain_alert.get(station, RAIN_ALERT_MM):
        reasons.append("chuva")
    if (d.get("temperature_c") or 0) >= _temp_alert.get(station, TEMP_ALERT_C):
        reasons.append("calor")
    return reasons


def parse_sensors(v) -> dict:
    """Aceita só {"nome": "estado"} com textos curtos (o payload vem de fora)."""
    if not isinstance(v, dict):
        return {}
    return {str(k)[:24]: str(x)[:16] for k, x in list(v.items())[:10] if isinstance(x, str)}


def sensor_changes(station: str, sensors: dict) -> list:
    """Compara com a leitura anterior e devolve [(peça, estado)] que mudaram."""
    before = _sensors.get(station, {})
    changed = [(k, v) for k, v in sensors.items() if before.get(k, SENSOR_OK) != v]   # 1ª vez: só avisa se veio com erro
    _sensors[station] = sensors
    return changed


SENSOR_NAMES = {"dht11": "Sensor DHT11", "dht22": "Sensor DHT22", "htu21d": "Sensor HTU21D",
                "pluviometro": "Pluviômetro", "lcd": "Tela LCD"}


def alert_message(station: str, d: dict, reasons: list):
    """Avisa por Telegram/e-mail quando o alerta COMEÇA e quando ACABA (não a cada leitura)."""
    was = _alerting.get(station, False)
    _alerting[station] = bool(reasons)
    if reasons and not was:
        partes = []
        if "chuva" in reasons:
            partes.append(f"chuva de {d.get('rainfall_mm')} mm na última leitura "
                          f"(limite {_rain_alert.get(station, RAIN_ALERT_MM):g} mm)")
        if "calor" in reasons:
            partes.append(f"temperatura de {d.get('temperature_c')} °C "
                          f"(limite {_temp_alert.get(station, TEMP_ALERT_C):g} °C)")
        notify.send(station, "alert", "🚨 Risco para a dengue (clima bom para criadouros): " + " e ".join(partes) + ".")
    elif was and not reasons:
        notify.send(station, "alert_end", "✅ Alerta encerrado: chuva e temperatura voltaram ao normal.")


def log_event(station, kind, detail=""):
    with _db_lock:
        _db.execute("INSERT INTO events(ts,station_id,kind,detail) VALUES(?,?,?,?)",
                    (int(time.time()), station, kind, detail))
        _db.commit()


def handle_message(topic: str, payload: bytes):
    """Processa uma mensagem MQTT. Retorna dict para broadcast ou None."""
    parts = topic.split("/")
    if len(parts) != 4 or "/".join(parts[:2]) != ROOT:
        return None
    station, kind = parts[2], parts[3]
    text = payload.decode(errors="replace")
    if kind == "status":
        st = text.strip().strip('"').lower()
        if st in ("online", "offline"):
            before = _status.get(station)
            _status[station] = st
            log_event(station, "status", st)
            if before and before != st:   # só na mudança (o broker reenvia o status retido a cada conexão)
                notify.send(station, "status", "🔌 Estação desconectou: sem dados até ela voltar."
                            if st == "offline" else "🔌 Estação voltou a se conectar.")
            return {"type": "status", "station_id": station, "status": st}
        return None
    if kind == "ack":
        learn_rain_alert(station, text)
        log_event(station, "ack", text)
        return {"type": "ack", "station_id": station, "data": text}
    if kind != "telemetry":
        return None
    try:
        d = json.loads(text)
        if not isinstance(d, dict):
            raise ValueError
    except ValueError:
        log_event(station, "bad_payload", text[:200])
        return None
    reasons = compute_alert(d, station)
    sensors = parse_sensors(d.get("sensors"))
    fault = bool(d.get("fault")) or any(v != SENSOR_OK for v in sensors.values())
    uptime = d.get("uptime_s") if isinstance(d.get("uptime_s"), int) else None
    net = d.get("net") if d.get("net") in ("IPv4", "IPv6") else None   # versão de IP placa -> broker
    now = int(time.time())
    row = (station, int(d.get("timestamp") or now), now,
           d.get("temperature_c"), d.get("relative_humidity"), d.get("rainfall_mm"),
           d.get("battery_voltage"), d.get("latitude"), d.get("longitude"), 1 if reasons else 0,
           json.dumps(sensors) if sensors else None, 1 if fault else 0, uptime, net)
    with _db_lock:
        _db.execute("INSERT INTO telemetry(station_id,ts,recv_ts,temperature_c,relative_humidity,"
                    "rainfall_mm,battery_voltage,latitude,longitude,alert,sensors,fault,uptime_s,net) "
                    "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)", row)
        _db.commit()
    _status.setdefault(station, "online")
    if reasons:
        log_event(station, "alert", ",".join(reasons))
    alert_message(station, d, reasons)
    for name, state in sensor_changes(station, sensors):
        log_event(station, "sensor_ok" if state == SENSOR_OK else "sensor_erro", f"{name}: {state}")
        nome = SENSOR_NAMES.get(name, name)
        notify.send(station, "sensor:" + name,
                    f"✅ {nome} voltou a funcionar." if state == SENSOR_OK else
                    f"⚠️ {nome} com leitura instável (mau contato?)." if state == "instavel" else
                    f"❌ {nome} parou de responder.")
    return {"type": "telemetry", "station_id": station, "alert": reasons, **d,
            "sensors": sensors, "fault": fault, "recv_ts": now}


def _broadcast(msg):
    if not msg or _loop is None:
        return
    for ws in list(_clients):
        asyncio.run_coroutine_threadsafe(_safe_send(ws, msg), _loop)


async def _safe_send(ws, msg):
    try:
        await ws.send_json(msg)
    except Exception:
        _clients.discard(ws)


def _on_connect(c, userdata, flags, rc, props=None):
    c.subscribe([(f"{ROOT}/+/telemetry", 1), (f"{ROOT}/+/status", 1), (f"{ROOT}/+/ack", 1)])


def _on_message(c, userdata, msg):
    try:
        _broadcast(handle_message(msg.topic, msg.payload))
    except Exception as e:  # nunca derrubar a thread MQTT
        print("erro handle_message:", e)


def start_mqtt():
    global _mqtt
    _mqtt = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"antecedengue-backend-{os.getpid()}")  # nome único: dois servidores no mesmo broker não se derrubam
    if MQTT_USER:
        _mqtt.username_pw_set(MQTT_USER, MQTT_PASS)
    _mqtt.on_connect = _on_connect
    _mqtt.on_message = _on_message
    _mqtt.reconnect_delay_set(1, 30)
    _mqtt.connect_async(MQTT_HOST, MQTT_PORT, 30)
    _mqtt.loop_start()


BEACON_PORT = int(os.getenv("BEACON_PORT", "47474"))


def _local_ipv4() -> list[str]:
    try:
        ips = {a[4][0] for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)}
    except OSError:
        ips = set()
    return sorted(ip for ip in ips if not ip.startswith("127."))


def _ipv6_by_ipv4() -> dict:
    """IPv6 de cada placa de rede, indexado pelo IPv4 dela (o aviso vai pela mesma placa de rede).
    Global/ULA primeiro, link-local (fe80::) depois. Sem psutil, devolve vazio (placa fica em IPv4)."""
    try:
        import psutil
    except ImportError:
        return {}
    out = {}
    for addrs in psutil.net_if_addrs().values():
        v4 = [a.address for a in addrs if a.family == socket.AF_INET]
        v6 = [a.address.split("%")[0] for a in addrs if a.family == socket.AF_INET6]
        v6 = sorted((a for a in v6 if a != "::1"), key=lambda a: a.lower().startswith("fe80"))
        for ip in v4:
            out[ip] = v6[:3]
    return out


def beacon_message(port: int, v6: list) -> bytes:
    """'antecedengue-broker 1883 fe80::1,2804::5': a placa tenta os IPv6 primeiro e cai para o IPv4 de quem mandou."""
    return (f"antecedengue-broker {port}" + (" " + ",".join(v6) if v6 else "")).encode()[:200]


def _beacon_loop():
    """Avisa na rede local, a cada 2 s, que o broker está neste PC.
    A placa ouve o aviso e conecta no IP de quem mandou, então não precisa gravar o IP no firmware
    (o IP muda entre o Wi-Fi de casa e o roteador do celular). O aviso também leva o IPv6 do PC."""
    while True:
        v6 = _ipv6_by_ipv4()
        for ip in _local_ipv4():
            msg = beacon_message(MQTT_PORT, v6.get(ip, []))
            try:
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
                    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
                    s.bind((ip, 0))
                    s.sendto(msg, (ip.rsplit(".", 1)[0] + ".255", BEACON_PORT))
                    s.sendto(msg, ("255.255.255.255", BEACON_PORT))
            except OSError:
                pass
        time.sleep(2)


def start_beacon():
    # só faz sentido quando o broker roda neste mesmo PC
    if MQTT_HOST in ("localhost", "127.0.0.1", "::1") and os.getenv("BEACON", "1") != "0":
        threading.Thread(target=_beacon_loop, daemon=True, name="beacon").start()


@asynccontextmanager
async def lifespan(app):
    global _loop
    _loop = asyncio.get_running_loop()
    if _db is None:
        init_db()
    if os.getenv("DISABLE_MQTT") != "1":
        start_mqtt()
        start_beacon()
    yield
    if _mqtt:
        _mqtt.loop_stop()


app = FastAPI(title="AnteceDengue API", lifespan=lifespan)


class Cmd(BaseModel):
    led: bool | None = None
    interval_s: int | None = Field(default=None, ge=2, le=3600)
    rain_alert_mm: float | None = Field(default=None, ge=0, le=500)
    restart: bool | None = None   # true = a placa reinicia (volta com a configuração padrão)
    ativo: bool | None = None     # true = estação mede e envia; false = fica parada esperando


def broker_ip_family():
    """Versão de IP da conexão ativa com o broker ('IPv6', 'IPv4' ou None se desconectado)."""
    try:
        sock = _mqtt.socket() if _mqtt else None
        if sock is None:
            return None
        return "IPv6" if sock.family == socket.AF_INET6 else "IPv4"
    except Exception:
        return None


@app.get("/api/health")
def health():
    return {"ok": True, "mqtt": bool(_mqtt and _mqtt.is_connected()), "ip": broker_ip_family(),
            "notify": notify.channels(), "notify_error": notify.last_error,
            "ntfy_topic": os.getenv("NTFY_TOPIC") or None}


@app.post("/api/notify/test")
def notify_test():
    """Manda uma mensagem de teste pelos canais configurados (ntfy/Telegram/e-mail)."""
    if not notify.channels():
        raise HTTPException(400, "nenhum canal configurado (NTFY_TOPIC, TELEGRAM_TOKEN/TELEGRAM_CHAT_ID ou SMTP no .env)")
    notify.send("teste", "teste", "🔔 Teste do AnteceDengue: os avisos estão chegando.", force=True)
    return {"sent": notify.channels()}


@app.get("/api/stations")
def stations():
    with _db_lock:
        rows = _db.execute(
            "SELECT t.* FROM telemetry t JOIN (SELECT station_id, MAX(id) mid FROM telemetry "
            "GROUP BY station_id) m ON t.id=m.mid").fetchall()
    out = [row_out(r) | {"status": _status.get(r["station_id"], "unknown")} for r in rows]
    # estação que conectou mas ainda não mandou leitura (por exemplo, ligou desativada)
    known = {o["station_id"] for o in out}
    out += [{"station_id": s, "status": st} for s, st in sorted(_status.items()) if s not in known]
    return out


def row_out(r) -> dict:
    d = dict(r)
    d["sensors"] = json.loads(d["sensors"]) if d.get("sensors") else {}
    d["fault"] = bool(d.get("fault"))
    return d


RAW_RECENT_S = 2 * 3600   # últimas 2 h vão leitura por leitura; o resto vai resumido
MAX_OLD_POINTS = 1500     # teto de pontos resumidos (o gráfico de 30 dias continua leve)


def _resume(rows: list) -> list:
    """Junta leituras antigas em blocos de tempo: média de T/UR, maior chuva do bloco (não esconde alerta).
    Cada ponto resumido leva "span_s" (tamanho do bloco) para o painel não ver buraco entre blocos."""
    if len(rows) <= MAX_OLD_POINTS:
        return [row_out(r) for r in rows]
    t0, t1 = rows[0]["recv_ts"], rows[-1]["recv_ts"]
    step = max(1, (t1 - t0) // MAX_OLD_POINTS + 1)
    out, bloco = [], []

    def fecha():
        if not bloco:
            return
        d = row_out(bloco[-1])
        for k in ("temperature_c", "relative_humidity"):
            v = [r[k] for r in bloco if r[k] is not None]
            d[k] = round(sum(v) / len(v), 2) if v else None
        chuva = [r["rainfall_mm"] for r in bloco if r["rainfall_mm"] is not None]
        d["rainfall_mm"] = max(chuva) if chuva else None
        d["span_s"] = step
        d["n"] = len(bloco)
        out.append(d)

    inicio = t0
    for r in rows:
        if r["recv_ts"] >= inicio + step:
            fecha()
            bloco = []
            inicio = r["recv_ts"] - (r["recv_ts"] - t0) % step
        bloco.append(r)
    fecha()
    return out


@app.get("/api/telemetry")
def telemetry(station: str, limit: int = 200, hours: float | None = None):
    """Sem hours: as últimas `limit` leituras. Com hours: tudo desde N horas atrás
    (recentes completas, antigas resumidas), para o histórico não sumir quando o painel reabre."""
    if hours is None:
        limit = max(1, min(limit, 5000))
        with _db_lock:
            rows = _db.execute("SELECT * FROM telemetry WHERE station_id=? ORDER BY id DESC LIMIT ?",
                               (station, limit)).fetchall()
        return [row_out(r) for r in reversed(rows)]
    agora = int(time.time())
    desde = agora - int(max(0.01, min(hours, 24 * 366)) * 3600)
    corte = agora - RAW_RECENT_S
    with _db_lock:
        antigas = _db.execute("SELECT * FROM telemetry WHERE station_id=? AND recv_ts>=? AND recv_ts<? "
                              "ORDER BY id", (station, desde, corte)).fetchall()
        recentes = _db.execute("SELECT * FROM telemetry WHERE station_id=? AND recv_ts>=? ORDER BY id",
                               (station, max(desde, corte))).fetchall()
    return _resume(antigas) + [row_out(r) for r in recentes]


CSV_COLS = ("station_id", "ts", "recv_ts", "temperature_c", "relative_humidity", "rainfall_mm",
            "alert", "fault", "uptime_s", "net")


@app.get("/api/export.csv")
def export_csv(station: str):
    """Todas as leituras guardadas da estação, em planilha (abre no Excel/Sheets)."""
    import csv
    import io
    from datetime import datetime
    with _db_lock:
        rows = _db.execute("SELECT * FROM telemetry WHERE station_id=? ORDER BY id", (station,)).fetchall()
    buf = io.StringIO()
    w = csv.writer(buf, delimiter=";")
    w.writerow(("data_hora",) + CSV_COLS + ("latencia_s",))
    for r in rows:
        w.writerow((datetime.fromtimestamp(r["recv_ts"]).strftime("%d/%m/%Y %H:%M:%S"),)
                   + tuple("" if r[c] is None else r[c] for c in CSV_COLS)
                   + (r["recv_ts"] - r["ts"],))
    nome = "antecedengue_" + "".join(c for c in station if c.isalnum() or c in "-_")[:32] + f"_{datetime.now():%Y-%m-%d}.csv"
    from fastapi.responses import Response
    return Response("﻿" + buf.getvalue(), media_type="text/csv; charset=utf-8",
                    headers={"Content-Disposition": f'attachment; filename="{nome}"'})


@app.get("/api/events")
def events(limit: int = 50):
    with _db_lock:
        rows = _db.execute("SELECT * FROM events ORDER BY id DESC LIMIT ?", (min(limit, 500),)).fetchall()
    return [dict(r) for r in rows]


@app.post("/api/cmd/{station}")
def send_cmd(station: str, cmd: Cmd):
    body = cmd.model_dump(exclude_none=True)
    if not body:
        raise HTTPException(400, "comando vazio")
    if _mqtt is None:
        raise HTTPException(503, "MQTT indisponível")
    _mqtt.publish(f"{ROOT}/{station}/cmd", json.dumps(body), qos=1)
    log_event(station, "cmd", json.dumps(body))
    return {"sent": body}


@app.websocket("/ws")
async def ws(ws: WebSocket):
    await ws.accept()
    _clients.add(ws)
    try:
        while True:
            await ws.receive_text()
    except WebSocketDisconnect:
        pass
    finally:
        _clients.discard(ws)


if FRONTEND.exists():
    @app.get("/")
    def index():
        return FileResponse(FRONTEND / "index.html")

    app.mount("/static", StaticFiles(directory=FRONTEND), name="static")


if __name__ == "__main__":
    # python main.py: painel em IPv4 e IPv6 na mesma porta (o "--host ::" do uvicorn no Windows só atende IPv6)
    import uvicorn
    port = int(os.getenv("PORT", "8000"))
    if socket.has_dualstack_ipv6():
        sock = socket.create_server(("::", port), family=socket.AF_INET6, dualstack_ipv6=True)
    else:
        sock = socket.create_server(("0.0.0.0", port))
    uvicorn.Server(uvicorn.Config(app, log_level="info")).run(sockets=[sock])
