#!/usr/bin/env python3
"""Associe un compte Spotify au robot, sans écrire le refresh token sur le disque.

Le navigateur revient sur http://127.0.0.1:8888/callback. Cette adresse exacte
doit être enregistrée dans le tableau de bord Spotify. Le jeton traverse ensuite
le réseau local en HTTP, vers une session déjà ouverte, et n'est pas affiché.
"""

import argparse
import base64
import getpass
import hashlib
import http.server
import json
import os
import secrets
import sys
import threading
import urllib.error
import urllib.parse
import urllib.request
import webbrowser

REDIRECT_URI = "http://127.0.0.1:8888/callback"
SCOPE = "user-read-playback-state"
RFC_VERIFIER = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk"
RFC_CHALLENGE = "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"


def code_challenge(verifier: str) -> str:
    digest = hashlib.sha256(verifier.encode("ascii")).digest()
    return base64.urlsafe_b64encode(digest).decode("ascii").rstrip("=")


def self_test() -> int:
    got = code_challenge(RFC_VERIFIER)
    if got != RFC_CHALLENGE:
        print("vecteur PKCE incorrect", file=sys.stderr)
        return 1
    print("vecteur PKCE RFC 7636 ok")
    return 0


class Callback(http.server.BaseHTTPRequestHandler):
    result = {}
    expected_state = ""

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path != "/callback":
            self.send_response(404)
            self.end_headers()
            return
        query = urllib.parse.parse_qs(parsed.query)
        state = query.get("state", [""])[0]
        if not secrets.compare_digest(state, Callback.expected_state):
            self.send_response(400)
            self.end_headers()
            self.wfile.write(b"etat incorrect")
            Callback.result["error"] = "etat"
            return
        if "error" in query:
            self.send_response(400)
            self.end_headers()
            self.wfile.write(b"autorisation refusee")
            Callback.result["error"] = query["error"][0]
            return
        code = query.get("code", [""])[0]
        if not code:
            self.send_response(400)
            self.end_headers()
            Callback.result["error"] = "code absent"
            return
        Callback.result["code"] = code
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.end_headers()
        self.wfile.write(
            "<!doctype html><meta charset=utf-8><title>Dancing Robot</title>"
            "<p>Autorisation recue. Cette fenetre peut se fermer.</p>".encode("utf-8")
        )

    def log_message(self, fmt, *args):
        return


def exchange(client_id: str, code: str, verifier: str) -> dict:
    form = urllib.parse.urlencode(
        {
            "grant_type": "authorization_code",
            "code": code,
            "redirect_uri": REDIRECT_URI,
            "client_id": client_id,
            "code_verifier": verifier,
        }
    ).encode("ascii")
    request = urllib.request.Request(
        "https://accounts.spotify.com/api/token",
        data=form,
        method="POST",
        headers={"Content-Type": "application/x-www-form-urlencoded"},
    )
    with urllib.request.urlopen(request, timeout=20) as response:
        payload = json.loads(response.read().decode("utf-8"))
    if "refresh_token" not in payload:
        raise RuntimeError("Spotify n'a pas renvoye de refresh token")
    return payload


def robot_post(url: str, payload: dict, cookie: str | None) -> tuple[int, str, bytes]:
    body = json.dumps(payload).encode("utf-8")
    headers = {"Content-Type": "application/json", "X-Dancing-Robot": "1"}
    if cookie:
        headers["Cookie"] = cookie
    request = urllib.request.Request(url, data=body, method="POST", headers=headers)
    try:
        with urllib.request.urlopen(request, timeout=15) as response:
            raw = response.read()
            set_cookie = response.headers.get("Set-Cookie", "")
            return response.status, set_cookie, raw
    except urllib.error.HTTPError as error:
        return error.code, "", error.read()


def session_cookie(header: str) -> str:
    for part in header.split(";"):
        item = part.strip()
        if item.startswith("dr="):
            return item.split(",", 1)[0]
    return ""


def provision(client_id: str, host: str, password: str) -> int:
    verifier = secrets.token_urlsafe(64)
    state = secrets.token_urlsafe(18)
    Callback.expected_state = state
    Callback.result = {}
    query = urllib.parse.urlencode(
        {
            "response_type": "code",
            "client_id": client_id,
            "redirect_uri": REDIRECT_URI,
            "scope": SCOPE,
            "code_challenge_method": "S256",
            "code_challenge": code_challenge(verifier),
            "state": state,
        }
    )
    authorize = "https://accounts.spotify.com/authorize?" + query
    server = http.server.HTTPServer(("127.0.0.1", 8888), Callback)
    thread = threading.Thread(target=server.handle_request, daemon=True)
    thread.start()
    print("Ouverture du navigateur. Redirection attendue :", REDIRECT_URI)
    webbrowser.open(authorize)
    thread.join(timeout=180)
    server.server_close()
    code = Callback.result.get("code", "")
    if not code:
        print("Autorisation non recue.", file=sys.stderr)
        return 1
    try:
        tokens = exchange(client_id, code, verifier)
    except (urllib.error.URLError, RuntimeError, json.JSONDecodeError) as error:
        print("Echange du code refuse.", file=sys.stderr)
        print(type(error).__name__, file=sys.stderr)
        return 1
    refresh = tokens.get("refresh_token", "")
    verifier = ""
    code = ""
    base = "http://" + host
    status, set_cookie, raw = robot_post(base + "/api/login", {"password": password}, None)
    password = ""
    if status != 200:
        print("Connexion au robot refusee.", file=sys.stderr)
        refresh = ""
        return 1
    cookie = session_cookie(set_cookie)
    if not cookie:
        print("Session absente.", file=sys.stderr)
        refresh = ""
        return 1
    status, _, raw = robot_post(
        base + "/api/spotify",
        {"clientId": client_id, "refreshToken": refresh},
        cookie,
    )
    leaked = refresh.encode("utf-8") in raw
    refresh = ""
    tokens.clear()
    if status != 200 or leaked or b"refreshToken" in raw:
        print("Le robot n'a pas accepte le jeton.", file=sys.stderr)
        return 1
    print("Spotify enregistre sur le robot. Le jeton n'est pas affiche.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Associe Spotify a un Dancing Robot.")
    parser.add_argument("--self-test", action="store_true", help="verifie le vecteur PKCE et quitte")
    parser.add_argument("--client-id", default="", help="Client ID public de l'application Spotify")
    parser.add_argument("--host", default="dancingrobot.local", help="nom ou IP du robot sur le reseau local")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    client_id = args.client_id.strip() or input("Client ID : ").strip()
    if len(client_id) < 8:
        print("Client ID trop court.", file=sys.stderr)
        return 1
    password = os.environ.get("DANCING_ROBOT_PASSWORD", "")
    if not password:
        password = getpass.getpass("Mot de passe du robot : ")
    if not password:
        print("Mot de passe absent.", file=sys.stderr)
        return 1
    return provision(client_id, args.host.strip(), password)


if __name__ == "__main__":
    sys.exit(main())
