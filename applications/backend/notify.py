"""Avisos fora do painel (bônus do edital: alertas por app de mensagem / e-mail).

Liga sozinho se as variáveis existirem (no ambiente ou no arquivo applications/backend/.env):
  ntfy:     NTFY_TOPIC (nome do canal; no celular, app "ntfy" > assinar esse nome). Sem conta e sem token.
            NTFY_SERVER muda o servidor (padrão https://ntfy.sh)
  Telegram: TELEGRAM_TOKEN (do @BotFather) e TELEGRAM_CHAT_ID (quem recebe)
  E-mail:   SMTP_HOST, SMTP_PORT (587), SMTP_USER, SMTP_PASS, ALERT_EMAIL_TO
Só avisa quando algo MUDA (começou/acabou alerta, peça quebrou/voltou, estação caiu/voltou),
e no máximo 1 aviso igual por estação a cada NOTIFY_COOLDOWN_S segundos (padrão 300).
O envio roda numa thread separada: se a internet cair, o backend continua funcionando.
"""
import json
import os
import smtplib
import threading
import time
import urllib.parse
import urllib.request
from email.message import EmailMessage

COOLDOWN_S = int(os.getenv("NOTIFY_COOLDOWN_S", "300"))
_last: dict = {}            # (estação, tipo) -> instante do último aviso
_lock = threading.Lock()
last_error: str | None = None


def _cfg(name, default=None):
    return os.getenv(name, default)


def channels() -> list:
    out = []
    if _cfg("NTFY_TOPIC"):
        out.append("ntfy")
    if _cfg("TELEGRAM_TOKEN") and _cfg("TELEGRAM_CHAT_ID"):
        out.append("telegram")
    if _cfg("SMTP_HOST") and _cfg("ALERT_EMAIL_TO"):
        out.append("email")
    return out


def ntfy_url() -> str | None:
    t = _cfg("NTFY_TOPIC")
    return f"{_cfg('NTFY_SERVER', 'https://ntfy.sh').rstrip('/')}/{urllib.parse.quote(t)}" if t else None


def _ntfy(text: str):
    """Notificação no celular pelo app ntfy (o servidor só faz um POST com o texto)."""
    alerta = text.startswith(("🚨", "❌", "⚠️", "🔌 Estação desconectou"))
    req = urllib.request.Request(ntfy_url(), data=text.encode("utf-8"), headers={
        "Title": "AnteceDengue", "Priority": "high" if alerta else "default",
        "Tags": "mosquito" if alerta else "white_check_mark"})
    with urllib.request.urlopen(req, timeout=10) as r:
        if r.status != 200:
            raise RuntimeError(f"ntfy respondeu {r.status}")


def _telegram(text: str):
    url = f"https://api.telegram.org/bot{_cfg('TELEGRAM_TOKEN')}/sendMessage"
    data = urllib.parse.urlencode({"chat_id": _cfg("TELEGRAM_CHAT_ID"), "text": text}).encode()
    with urllib.request.urlopen(urllib.request.Request(url, data=data), timeout=10) as r:
        if not json.loads(r.read()).get("ok"):
            raise RuntimeError("Telegram recusou a mensagem")


def _email(text: str):
    msg = EmailMessage()
    msg["Subject"] = "AnteceDengue: " + text.splitlines()[0][:80]
    msg["From"] = _cfg("SMTP_USER") or "antecedengue@localhost"
    msg["To"] = _cfg("ALERT_EMAIL_TO")
    msg.set_content(text)
    with smtplib.SMTP(_cfg("SMTP_HOST"), int(_cfg("SMTP_PORT", "587")), timeout=15) as s:
        s.starttls()
        if _cfg("SMTP_USER"):
            s.login(_cfg("SMTP_USER"), _cfg("SMTP_PASS") or "")
        s.send_message(msg)


SENDERS = {"ntfy": _ntfy, "telegram": _telegram, "email": _email}


def _deliver(text: str):
    global last_error
    for ch in channels():
        try:
            SENDERS[ch](text)
        except Exception as e:  # sem internet, token errado etc.: registra e segue
            last_error = f"{ch}: {e}"
            print("erro ao avisar por", last_error)


def send(station: str, kind: str, text: str, force: bool = False) -> bool:
    """Agenda o aviso. Devolve False se não há canal configurado ou se está no intervalo mínimo."""
    if not channels():
        return False
    now = time.time()
    with _lock:
        if not force and now - _last.get((station, kind), 0) < COOLDOWN_S:
            return False
        _last[(station, kind)] = now
    hora = time.strftime("%H:%M", time.localtime(now))
    threading.Thread(target=_deliver, args=(f"{text}\nEstação {station} · {hora}",), daemon=True).start()
    return True


def reset():
    _last.clear()
