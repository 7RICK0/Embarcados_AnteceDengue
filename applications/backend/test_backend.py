import json
import os

os.environ["DISABLE_MQTT"] = "1"
os.environ["DB_PATH"] = ":memory:"
# os testes nao usam os avisos configurados no .env deste pc (vazio = desligado)
for _k in ("NTFY_TOPIC", "TELEGRAM_TOKEN", "TELEGRAM_CHAT_ID", "SMTP_HOST", "ALERT_EMAIL_TO"):
    os.environ[_k] = ""

import pytest
from fastapi.testclient import TestClient

import main


@pytest.fixture(autouse=True)
def fresh_db():
    main.init_db(":memory:")
    main._status.clear()
    yield


def pub(station, kind, payload):
    raw = payload if isinstance(payload, bytes) else (
        payload.encode() if isinstance(payload, str) else json.dumps(payload).encode())
    return main.handle_message(f"antecedengue/v1/{station}/{kind}", raw)


def test_telemetry_stored_and_listed():
    r = pub("rec01", "telemetry", {"timestamp": 1700000000, "temperature_c": 28.5,
                                   "relative_humidity": 70, "rainfall_mm": 0.4, "battery_voltage": 3.9})
    assert r["type"] == "telemetry" and r["alert"] == []
    with TestClient(main.app) as c:
        st = c.get("/api/stations").json()
        assert st[0]["station_id"] == "rec01" and st[0]["temperature_c"] == 28.5
        hist = c.get("/api/telemetry", params={"station": "rec01"}).json()
        assert len(hist) == 1


def test_alert_rain_and_heat():
    r = pub("rec01", "telemetry", {"temperature_c": 36, "rainfall_mm": 12})
    assert set(r["alert"]) == {"chuva", "calor"}


def test_rain_alert_follows_board_ack():
    assert pub("rec01", "telemetry", {"rainfall_mm": 6})["alert"] == []
    pub("rec01", "ack", {"interval_s": 10, "rain_alert_mm": 5, "led": False})   # formato do firmware
    assert pub("rec01", "telemetry", {"rainfall_mm": 6})["alert"] == ["chuva"]
    assert pub("rec02", "telemetry", {"rainfall_mm": 6})["alert"] == []          # outra estacao: padrao
    pub("rec02", "ack", {"applied": {}, "cfg": {"rain_alert_mm": 2.0}})          # formato do simulador
    assert pub("rec02", "telemetry", {"rainfall_mm": 3})["alert"] == ["chuva"]


def test_rain_alert_survives_restart(tmp_path):
    db = str(tmp_path / "t.db")
    main.init_db(db)
    pub("rec01", "ack", {"rain_alert_mm": 5})
    main._db.close()
    main.init_db(db)   # backend reiniciado
    assert pub("rec01", "telemetry", {"rainfall_mm": 6})["alert"] == ["chuva"]
    main._db.close()


def test_bad_ack_ignored():
    pub("rec01", "ack", "nao json")
    pub("rec01", "ack", {"rain_alert_mm": True})
    assert "rec01" not in main._rain_alert


def test_bad_payload_ignored_and_logged():
    assert pub("rec01", "telemetry", "{nao json") is None
    assert pub("rec01", "telemetry", "[1,2]") is None
    with TestClient(main.app) as c:
        ev = c.get("/api/events").json()
        assert any(e["kind"] == "bad_payload" for e in ev)


def test_status_lwt():
    assert pub("rec01", "status", "offline")["status"] == "offline"
    assert main._status["rec01"] == "offline"
    assert pub("rec01", "status", "lixo") is None


def test_foreign_topic_ignored():
    assert main.handle_message("outro/topico/x/telemetry", b"{}") is None


def test_cmd_validation():
    with TestClient(main.app) as c:
        assert c.post("/api/cmd/rec01", json={}).status_code == 400
        assert c.post("/api/cmd/rec01", json={"interval_s": 1}).status_code == 422
        assert c.post("/api/cmd/rec01", json={"led": True}).status_code == 503  # sem mqtt nos testes


def test_health_reports_ip_family():
    with TestClient(main.app) as c:
        h = c.get("/api/health").json()
        assert h["ok"] is True and "ip" in h and h["ip"] is None   # mqtt desligado nos testes


def test_sensor_error_reported_and_logged():
    # placa com o dht11 sem resposta: t/ur nulos, mas a leitura chega com o estado das pecas
    r = pub("rec01", "telemetry", {"temperature_c": None, "relative_humidity": None, "rainfall_mm": 3,
                                   "sensors": {"dht11": "erro", "pluviometro": "ok", "lcd": "ok"},
                                   "fault": True, "uptime_s": 42})
    assert r["fault"] is True and r["sensors"]["dht11"] == "erro" and r["alert"] == []
    pub("rec01", "telemetry", {"rainfall_mm": 0, "sensors": {"dht11": "erro", "pluviometro": "ok", "lcd": "ok"}})
    pub("rec01", "telemetry", {"temperature_c": 27, "relative_humidity": 60, "rainfall_mm": 0,
                               "sensors": {"dht11": "ok", "pluviometro": "ok", "lcd": "ok"}})
    with TestClient(main.app) as c:
        kinds = [(e["kind"], e["detail"]) for e in reversed(c.get("/api/events").json())]
        assert kinds == [("sensor_erro", "dht11: erro"), ("sensor_ok", "dht11: ok")]   # so nas mudancas
        st = c.get("/api/stations").json()[0]
        assert st["sensors"]["dht11"] == "ok" and st["fault"] is False
        hist = c.get("/api/telemetry", params={"station": "rec01"}).json()
        assert hist[0]["fault"] is True and hist[0]["temperature_c"] is None and hist[0]["uptime_s"] == 42


def test_sensors_field_sanitized():
    r = pub("rec01", "telemetry", {"rainfall_mm": 0, "sensors": {"lcd": "ausente", "x": 5, "y" * 50: "z" * 50}})
    assert r["sensors"] == {"lcd": "ausente", "y" * 24: "z" * 16} and r["fault"] is True
    assert pub("rec02", "telemetry", {"rainfall_mm": 0, "sensors": "lixo"})["sensors"] == {}


def test_old_database_gets_new_columns(tmp_path):
    import sqlite3
    db = str(tmp_path / "old.db")
    old = sqlite3.connect(db)
    old.execute("CREATE TABLE telemetry(id INTEGER PRIMARY KEY AUTOINCREMENT, station_id TEXT NOT NULL, ts INTEGER "
                "NOT NULL, recv_ts INTEGER NOT NULL, temperature_c REAL, relative_humidity REAL, rainfall_mm REAL, "
                "battery_voltage REAL, latitude REAL, longitude REAL, alert INTEGER DEFAULT 0)")
    old.commit(); old.close()
    main.init_db(db)
    assert pub("rec01", "telemetry", {"rainfall_mm": 1, "sensors": {"dht11": "ok"}})["fault"] is False
    main._db.close()


@pytest.fixture
def avisos(monkeypatch):
    """telegram de mentira: guarda as mensagens em vez de mandar (sem internet nos testes)."""
    import notify
    caixa = []
    monkeypatch.setenv("TELEGRAM_TOKEN", "x")
    monkeypatch.setenv("TELEGRAM_CHAT_ID", "1")
    monkeypatch.setitem(notify.SENDERS, "telegram", caixa.append)
    monkeypatch.setattr(notify.threading, "Thread",
                        lambda target, args, daemon: type("T", (), {"start": lambda s: target(*args)})())
    notify.reset()
    return caixa


def test_notify_only_on_changes(avisos):
    pub("rec01", "telemetry", {"rainfall_mm": 12, "temperature_c": 28})   # comeca o alerta
    pub("rec01", "telemetry", {"rainfall_mm": 15, "temperature_c": 28})   # continua: nao repete
    pub("rec01", "telemetry", {"rainfall_mm": 0, "temperature_c": 28})    # acabou
    assert len(avisos) == 2
    assert "Risco para a dengue" in avisos[0] and "12 mm" in avisos[0] and "Estação rec01" in avisos[0]
    assert "encerrado" in avisos[1]


def test_notify_sensor_and_status(avisos):
    pub("rec01", "status", "online")                                       # primeira vez: sem aviso
    pub("rec01", "telemetry", {"rainfall_mm": 0, "sensors": {"dht11": "erro"}})
    pub("rec01", "telemetry", {"rainfall_mm": 0, "sensors": {"dht11": "erro"}})
    pub("rec01", "status", "offline")
    assert avisos == [avisos[0], avisos[1]] and "DHT11 parou de responder" in avisos[0] and "desconectou" in avisos[1]


def test_notify_cooldown(avisos):
    import notify
    assert notify.send("rec01", "x", "a") is True
    assert notify.send("rec01", "x", "b") is False          # mesmo aviso em menos de 5 min: segura
    assert notify.send("rec01", "x", "c", force=True) is True


def test_notify_off_without_config(monkeypatch):
    import notify
    monkeypatch.delenv("TELEGRAM_TOKEN", raising=False)
    monkeypatch.delenv("SMTP_HOST", raising=False)
    monkeypatch.delenv("NTFY_TOPIC", raising=False)
    assert notify.channels() == [] and notify.send("rec01", "x", "a") is False
    with TestClient(main.app) as c:
        assert c.get("/api/health").json()["notify"] == []
        assert c.post("/api/notify/test").status_code == 400


def test_station_listed_before_first_reading():
    # placa liga desativada: conecta (status online) mas ainda nao manda leitura
    pub("rec02", "status", "online")
    with TestClient(main.app) as c:
        st = c.get("/api/stations").json()
    assert {"station_id": "rec02", "status": "online"} in st


def test_cmd_accepts_ativo():
    sent = []

    class FakeMqtt:
        def publish(self, topic, payload, qos=0):
            sent.append((topic, json.loads(payload)))

        def loop_stop(self):
            pass

    old = main._mqtt
    main._mqtt = FakeMqtt()
    try:
        with TestClient(main.app) as c:
            assert c.post("/api/cmd/rec01", json={"ativo": True}).status_code == 200
    finally:
        main._mqtt = old
    assert sent == [("antecedengue/v1/rec01/cmd", {"ativo": True})]


def _grava(station, recv_ts, temp, chuva):
    with main._db_lock:
        main._db.execute("INSERT INTO telemetry(station_id,ts,recv_ts,temperature_c,relative_humidity,rainfall_mm) "
                         "VALUES(?,?,?,?,?,?)", (station, recv_ts - 1, recv_ts, temp, 70, chuva))


def test_history_by_hours_keeps_old_data_summarized():
    import time
    agora = int(time.time())
    for i in range(3000):                       # 3000 leituras antigas (3 a 12 h atras)
        _grava("rec01", agora - 12 * 3600 + i * 10, 25 + (i % 2), 20 if i == 1500 else 0)
    for i in range(30):                         # 30 leituras recentes
        _grava("rec01", agora - 300 + i * 10, 30, 0)
    with TestClient(main.app) as c:
        h = c.get("/api/telemetry", params={"station": "rec01", "hours": 24}).json()
        recentes = [x for x in h if "span_s" not in x]
        antigas = [x for x in h if "span_s" in x]
        assert len(recentes) == 30 and 0 < len(antigas) <= main.MAX_OLD_POINTS
        assert max(x["rainfall_mm"] for x in antigas) == 20       # resumo nao esconde a chuva forte
        assert all(25 <= x["temperature_c"] <= 26 for x in antigas)
        assert [x["recv_ts"] for x in h] == sorted(x["recv_ts"] for x in h)
        assert len(c.get("/api/telemetry", params={"station": "rec01", "hours": 1}).json()) == 30


def test_export_csv():
    import time
    _grava("rec01", int(time.time()), 28.5, 1.5)
    with TestClient(main.app) as c:
        r = c.get("/api/export.csv", params={"station": "rec01"})
        assert r.status_code == 200 and "attachment" in r.headers["content-disposition"]
        linhas = r.text.lstrip("﻿").strip().splitlines()
        assert linhas[0].startswith("data_hora;station_id") and "28.5" in linhas[1] and linhas[1].endswith(";1")


def test_board_ip_version_saved():
    pub("rec01", "telemetry", {"temperature_c": 28, "net": "IPv6"})
    pub("rec01", "telemetry", {"temperature_c": 28, "net": "<script>"})   # valor estranho e ignorado
    with TestClient(main.app) as c:
        h = c.get("/api/telemetry", params={"station": "rec01"}).json()
        assert [x["net"] for x in h] == ["IPv6", None]


def test_beacon_message_carries_ipv6():
    assert main.beacon_message(1883, []) == b"antecedengue-broker 1883"
    assert main.beacon_message(1883, ["fe80::1", "2804::5"]) == b"antecedengue-broker 1883 fe80::1,2804::5"


def test_ntfy_channel_posts_text(monkeypatch):
    import notify
    for k in ("TELEGRAM_TOKEN", "TELEGRAM_CHAT_ID", "SMTP_HOST", "ALERT_EMAIL_TO"):
        monkeypatch.delenv(k, raising=False)
    monkeypatch.setenv("NTFY_TOPIC", "canal teste")
    assert notify.channels() == ["ntfy"]
    enviados = []

    class Resp:
        status = 200
        def __enter__(self): return self
        def __exit__(self, *a): return False

    def falso_urlopen(req, timeout):
        enviados.append((req.full_url, req.data.decode(), req.get_header("Priority")))
        return Resp()

    monkeypatch.setattr(notify.urllib.request, "urlopen", falso_urlopen)
    notify._ntfy("🚨 Risco para a dengue: chuva forte.")
    assert enviados == [("https://ntfy.sh/canal%20teste", "🚨 Risco para a dengue: chuva forte.", "high")]
    with TestClient(main.app) as c:
        assert c.get("/api/health").json()["ntfy_topic"] == "canal teste"


def test_heat_limit_follows_board_ack():
    assert pub("rec01", "telemetry", {"temperature_c": 34})["alert"] == []
    pub("rec01", "ack", {"interval_s": 10, "rain_alert_mm": 10, "temp_atencao_c": 30, "temp_alerta_c": 33})
    assert pub("rec01", "telemetry", {"temperature_c": 34})["alert"] == ["calor"]
