#!/usr/bin/env python3
"""
Car counter web service: shows the free parking spaces uploaded by the device
to approved Google users. pip install flask flask-wtf requests
"""

import hmac
import json
import logging
import os
import sys
import time

from flask import (Flask, g, render_template, request, flash, redirect, make_response, session, jsonify,
                   url_for as flask_url_for)
from flask_wtf import CSRFProtect

sys.path.insert(0, os.path.dirname(__file__))

import appsettings
import database
import helper
from oauth import ManualGoogleOAuth

# Runs on every startup path, including CGI where index.py is imported, not executed.
database.setup_initial_db()

application = Flask(__name__, static_url_path='/static', static_folder='static')
application.config['SECRET_KEY'] = appsettings.APP_SECRET_KEY
application.config['SESSION_COOKIE_NAME'] = 'car_counter'
application.config['WTF_CSRF_SECRET_KEY'] = application.config['SECRET_KEY']

logging.basicConfig(level=logging.INFO,
                    format="[%(asctime)s] %(levelname)s [%(name)s.%(funcName)s:%(lineno)d] %(message)s")
logger = logging.getLogger(__name__)

csrf = CSRFProtect(application)

CLIENT_SECRETS_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "client_secret.json")
google = None if application.debug else ManualGoogleOAuth(CLIENT_SECRETS_FILE)

DEVICE_LABELS = {"camera": "Camera module", "laser": "Laser counter"}


def safe_url_for(endpoint, **values):
    """On CGI hosting Flask's url_for prefixes the script path; strip it."""
    url = flask_url_for(endpoint, **values)
    script_name = request.environ.get('SCRIPT_NAME', '')
    if script_name and url.startswith(script_name):
        url = url[len(script_name):] or '/'
    return url


def render(template, **values):
    response = make_response(render_template(template, title=appsettings.APP_TITLE, url_for=safe_url_for, **values))
    response.headers["Cache-Control"] = "no-store, no-cache, must-revalidate, max-age=0"
    return response


def current_user():
    token = request.cookies.get('token')
    if not token:
        return None
    user = database.get_user(g.db, token=token)
    return user if user and user["authorized"] > 0 else None


def login_response(email):
    token = helper.generate_token()
    database.update_user(g.db, email, token=token)
    response = make_response(redirect(safe_url_for('index')))
    response.set_cookie('token', token, max_age=appsettings.MAX_COOKIE_AGE,
                        expires=time.time() + appsettings.MAX_COOKIE_AGE,
                        httponly=True, secure=request.is_secure, samesite='Lax')
    return response


def back_to_login(message):
    flash(message)
    response = redirect(safe_url_for('login'))
    response.set_cookie('token', 'None', expires=0)
    return response


def approve_and_notify(email, approval_token=None):
    if not database.approve_user(g.db, email, approval_token):
        return False
    try:
        helper.send_email(recipient=email, subject=f"{appsettings.APP_TITLE}: registration approved",
                          body=f"Your registration was approved. You can sign in at {request.host_url}")
    except Exception:
        logger.exception("Could not notify approved user %s", email)
        flash("User approved, but the confirmation email was not sent. They can sign in anyway.")
    return True


def identify_device(body):
    """Distinguishes 'camera' vs 'laser' module uploads; older camera firmware omits 'device'."""
    explicit = body.get('device') if 'device' in body else body.get('module')
    if explicit is not None:
        if not isinstance(explicit, str) or explicit not in DEVICE_LABELS:
            raise ValueError("Unknown device; expected 'camera' or 'laser'")
        return explicit
    settings = body.get('settings')
    if isinstance(settings, dict) and 'laser' in settings:
        return 'laser'
    return 'camera'


@application.before_request
def before_request():
    g.db = database.open_db()


@application.teardown_request
def teardown_request(exception):
    if hasattr(g, 'db'):
        database.close_db(g.db)


@application.route('/')
def index():
    user = current_user()
    if not user:
        return redirect(safe_url_for('login'))
    return render('home.html', user=user, device_labels=DEVICE_LABELS)


@application.route('/api/count', methods=['GET'])
def get_count():
    if not current_user():
        return jsonify(error="Sign in required"), 401
    devices = {
        dev_id: {"free": dev["free"], "updated_at": dev["updated_at"]}
        for dev_id, dev in database.get_devices(g.db).items()
    }
    # Server time lets the page judge how old the update is without trusting the viewer's clock.
    return jsonify({"free": None, "updated_at": None, "device": None,
                    **(database.get_count(g.db) or {}), "devices": devices, "now": int(time.time())})


@application.route('/api/count', methods=['POST'])
@csrf.exempt
def post_count():
    """Device upload: Authorization: Bearer <DEVICE_TOKEN>, JSON body {"free": <int>, "device": "camera"|"laser"}
    plus "rev" (settings revision applied), "settings" (when they changed) and "log"/"status" (when asked).
    Older camera firmware omits "device" and defaults to "camera"."""
    auth = request.headers.get('Authorization', '')
    if not hmac.compare_digest(auth.encode(), f"Bearer {appsettings.DEVICE_TOKEN}".encode()):
        return jsonify(error="Forbidden"), 403
    body = request.get_json(silent=True)
    free = body.get('free') if isinstance(body, dict) else None
    if not isinstance(free, int) or isinstance(free, bool) or not 0 <= free <= 999:
        return jsonify(error='Expected JSON {"free": <integer 0-999>}'), 400
    try:
        device_id = identify_device(body)
    except ValueError as error:
        return jsonify(error=str(error)), 400

    database.set_count(g.db, free, device_id)
    reply = database.get_count(g.db)
    if not isinstance(body.get('rev'), int) or isinstance(body['rev'], bool):  # older firmware
        return jsonify(reply)

    device = database.get_device(g.db, device_id)
    now = int(time.time())
    changes = {"device_rev": body['rev']}
    if isinstance(body.get('settings'), dict):
        changes.update(reported=body['settings'], reported_at=now)
    if isinstance(body.get('log'), str):
        status = body.get('status')
        changes.update(log=body['log'][-8192:], status=status if isinstance(status, dict) else None,
                       log_at=now, want_log=0)
        device['want_log'] = 0
        device['log_at'] = now
        if isinstance(status, dict) and isinstance(status.get('uptime_s'), int):
            database.add_log_lines(g.db, body['log'], status['uptime_s'], now, device_id)
    if body['rev'] == device['rev'] and device['pending'] is not None:
        changes['pending'] = None  # applied; drop it, it may hold a Wi-Fi password
    database.update_device(g.db, device_id, **changes)

    reply['rev'] = device['rev']
    if body['rev'] != device['rev'] and device['pending']:
        reply['settings'] = device['pending']
    # Also every 5 min, so log lines are collected for tuning (the device log holds only 4 KB).
    if device['want_log'] or now - (device['log_at'] or 0) > 300:
        reply['send_log'] = True
    return jsonify(reply)


SNAPSHOT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "snapshots")


@application.route('/api/snapshot', methods=['POST'])
@csrf.exempt
def post_snapshot():
    """Device tuning snapshot (firmware v17): JPEG frames joined in the body, their byte sizes in
    X-Sizes ("a,b,c") and the detection result in X-Label. Saved in snapshots/ for 3 days as
    <UTC time>_<n>.jpg plus <UTC time>.txt with the label."""
    auth = request.headers.get('Authorization', '')
    if not hmac.compare_digest(auth.encode(), f"Bearer {appsettings.DEVICE_TOKEN}".encode()):
        return jsonify(error="Forbidden"), 403
    data = request.get_data()
    try:
        sizes = [int(size) for size in request.headers.get('X-Sizes', '').split(',')]
    except ValueError:
        sizes = []
    if not 1 <= len(sizes) <= 3 or min(sizes) <= 0 or sum(sizes) != len(data) or len(data) > 2_000_000:
        return jsonify(error="X-Sizes must list the JPEG sizes in the body"), 400
    os.makedirs(SNAPSHOT_DIR, exist_ok=True)
    now = time.time()
    for name in os.listdir(SNAPSHOT_DIR):
        path = os.path.join(SNAPSHOT_DIR, name)
        if os.path.getmtime(path) < now - 3 * 86400:
            os.remove(path)
    stamp = time.strftime("%Y-%m-%d_%H%M%S", time.gmtime(now))
    offset = 0
    for index, size in enumerate(sizes):
        with open(os.path.join(SNAPSHOT_DIR, f"{stamp}_{index}.jpg"), "wb") as file:
            file.write(data[offset:offset + size])
        offset += size
    with open(os.path.join(SNAPSHOT_DIR, f"{stamp}.txt"), "w") as file:
        file.write(request.headers.get('X-Label', '')[:200] + "\n")
    return jsonify(ok=True)


# Device settings on the admin page: (key, label, minimum, maximum); booleans have range 0-1.
CAMERA_FIELDS = [
    ("framesize", "Frame size", 0, 15), ("quality", "JPEG quality (lower is better)", 4, 63),
    ("ae_level", "AE level", -2, 2), ("brightness", "Brightness", -2, 2), ("contrast", "Contrast", -2, 2),
    ("saturation", "Saturation", -2, 2), ("aec", "Auto exposure", 0, 1), ("aec2", "AEC DSP", 0, 1),
    ("aec_value", "Exposure (manual)", 0, 1200), ("agc", "Auto gain", 0, 1), ("agc_gain", "Gain (manual)", 0, 30),
    ("gainceiling", "Gain ceiling", 0, 6), ("awb", "Auto white balance", 0, 1), ("awb_gain", "AWB gain", 0, 1),
    ("wb_mode", "White balance mode", 0, 4), ("hmirror", "Mirror", 0, 1), ("vflip", "Flip", 0, 1),
    ("special_effect", "Special effect", 0, 6), ("colorbar", "Color bar", 0, 1), ("dcw", "Downsize (DCW)", 0, 1),
    ("bpc", "Black pixel correction", 0, 1), ("wpc", "White pixel correction", 0, 1),
    ("raw_gma", "Gamma", 0, 1), ("lenc", "Lens correction", 0, 1),
]
FRAME_SIZES = ["96x96", "160x120", "128x128", "176x144", "240x176", "240x240", "320x240", "320x320",
               "400x296", "480x320", "640x480", "800x600", "1024x768", "1280x720", "1280x1024", "1600x1200"]
DETECT_FIELDS = [
    ("pixel_diff", "Pixel change threshold (gray levels)", 1, 255),
    ("top", "Ignore rows above (% of height)", 0, 95),
    ("min_area", "Changed area for motion (%)", 1, 100),
    ("travel", "Travel for a crossing (% of width)", 10, 100),
    ("end_frames", "Quiet frames that end a pass", 1, 100),
    ("timeout_ms", "Motion timeout (ms)", 1000, 120000),
    ("settle_frames", "Still frames that adopt a change (light)", 2, 100),
    ("min_peak", "Peak changed area to count (%, people are smaller)", 1, 100),
    ("min_ms", "Pass duration to count (ms, bikes are faster)", 0, 60000),
    ("edge", "Start zone at each edge (%, lamp passes start mid-frame)", 1, 50),
]
LASER_FIELDS = [
    ("threshold_mm", "Detection distance threshold (mm)", 200, 4000),
    ("min_dist_mm", "Minimum valid distance (mm)", 0, 1000),
    ("hysteresis_mm", "Release hysteresis (mm)", 0, 1000),
    ("min_overlap_ms", "Min simultaneous overlap for car (ms)", 20, 5000),
    ("clear_ms", "Sensor clear hold time (ms)", 0, 2000),
    ("timeout_ms", "Crossing timeout (ms)", 2000, 120000),
    ("invert", "Direction (0 = A->B enters, 1 = B->A enters)", 0, 1),
]
WIFI_MODES = {"station": "Station + setup AP", "station_only": "Station only (setup AP after 5 min offline)",
              "ap": "Access point only"}


def admin_user():
    user = current_user()
    return user if user and user["authorized"] > 1 else None


def form_changes(form, reported, free):
    """Changed settings from the device form, as the device expects them; raises ValueError."""
    def number(name, minimum, maximum):
        value = int(form.get(name, ''))
        if not minimum <= value <= maximum:
            raise ValueError(f"{name} must be {minimum}-{maximum}")
        return value

    wanted = {
        "capacity": number("capacity", 1, 99),
        "colors": [int(form.get(f"color{i}", '')[1:], 16) for i in range(3)],
        "wifi": {"mode": form.get("wifi.mode"), "ssid": form.get("wifi.ssid", '')},
        "upload": {"url": form.get("upload.url", '').strip()},
    }
    if "camera" in reported:
        wanted["camera"] = {
            key: (1 if f"camera.{key}" in form else 0) if (low, high) == (0, 1)
            else number(f"camera.{key}", low, high)
            for key, _, low, high in CAMERA_FIELDS if key in reported.get("camera", {})
        }
    if "detect" in reported:
        wanted["detect"] = {
            key: number(f"detect.{key}", low, high)
            for key, _, low, high in DETECT_FIELDS if key in reported.get("detect", {})
        }
    if "laser" in reported:
        wanted["laser"] = {
            key: number(f"laser.{key}", low, high)
            for key, _, low, high in LASER_FIELDS if key in reported.get("laser", {})
        }

    if wanted["wifi"]["mode"] not in WIFI_MODES or len(wanted["wifi"]["ssid"]) > 32:
        raise ValueError("Invalid Wi-Fi mode or SSID")
    url = wanted["upload"]["url"]
    if len(url) > 200 or (url and not url.startswith("https://")):
        raise ValueError("Upload URL must start with https:// (or be empty to disable)")

    changes = {}
    for key, value in wanted.items():
        if isinstance(value, dict):
            changed = {name: item for name, item in value.items() if reported.get(key, {}).get(name) != item}
            if changed:
                changes[key] = changed
        elif reported.get(key) != value:
            changes[key] = value
    # Secrets are never reported back: an empty field keeps the current one.
    if form.get("wifi.password"):
        if not 8 <= len(form["wifi.password"]) <= 63:
            raise ValueError("Wi-Fi password must be 8-63 characters")
        changes.setdefault("wifi", {})["password"] = form["wifi.password"]
    if form.get("upload.token"):
        changes.setdefault("upload", {})["token"] = form["upload.token"][:100]
    # Compared with the count shown on the page, so cars counted meanwhile are kept.
    if number("free", 0, 99) != free:
        changes["free"] = number("free", 0, 99)
    return changes


@application.route('/device', methods=['GET'])
def device_page():
    user = admin_user()
    if not user:
        return redirect(safe_url_for('index'))
    devices = database.get_devices(g.db)
    device_id = request.args.get('id')
    if device_id not in DEVICE_LABELS:
        # Pick the most recently seen module, defaulting to camera.
        device_id = max(devices, key=lambda k: devices[k]["updated_at"] or 0)
    device = devices[device_id]
    # The form shows the device's values with not yet applied changes on top.
    shown = json.loads(json.dumps(device["reported"] or {}))
    for key, value in (device["pending"] or {}).items():
        if isinstance(value, dict):
            shown.setdefault(key, {}).update({name: item for name, item in value.items()
                                              if name not in ("password", "token")})
        elif key != "free":
            shown[key] = value
    device_free = device["free"] if device["free"] is not None else (database.get_count(g.db) or {}).get("free")
    return render('device.html', user=user, device_id=device_id, device_labels=DEVICE_LABELS,
                  devices=devices, device=device, shown=shown, device_free=device_free,
                  now=int(time.time()), camera_fields=CAMERA_FIELDS, frame_sizes=FRAME_SIZES,
                  detect_fields=DETECT_FIELDS, laser_fields=LASER_FIELDS, wifi_modes=WIFI_MODES,
                  when=lambda ts: time.strftime("%Y-%m-%d %H:%M:%S UTC", time.gmtime(ts)))


@application.route('/device', methods=['POST'])
def device_post():
    if not admin_user():
        return redirect(safe_url_for('index'))
    device_id = request.form.get('device_id', 'camera')
    if device_id not in DEVICE_LABELS:
        device_id = 'camera'
    device = database.get_device(g.db, device_id)
    if request.form.get('action') == 'request_log':
        database.update_device(g.db, device_id, want_log=1)
        flash("Log requested; it arrives after the device's next upload (within 3 min).")
    elif device["reported"]:
        try:
            changes = form_changes(request.form, device["reported"], int(request.form.get("free_shown", '')))
        except ValueError as error:
            flash(f"Not saved: {error}")
            return redirect(safe_url_for('device_page', id=device_id))
        if not changes and not device["pending"]:
            flash("No changes.")
        else:
            # Unapplied earlier changes are part of the form values, except secrets.
            for section, secret in (("wifi", "password"), ("upload", "token")):
                old = (device["pending"] or {}).get(section, {}).get(secret)
                if old and secret not in changes.get(section, {}):
                    changes.setdefault(section, {})[secret] = old
            database.update_device(g.db, device_id, rev=device["rev"] + 1, pending=changes)
            flash("Saved. The device applies it after its next upload (within 3 min). New Wi-Fi or upload "
                  "settings are undone on the device if no upload works with them for 10 min.")
    return redirect(safe_url_for('device_page', id=device_id))


@application.route('/login')
def login():
    if application.debug:
        email = "local@localhost"
        if not database.get_user(g.db, email=email):
            database.add_user(g.db, email, None, None)
        database.update_user(g.db, email, authorized=2)
        return login_response(email)
    return render('signin.html')


@application.route('/authorize')
def authorize():
    return google.authorize_redirect(f"https://{request.host}{safe_url_for('oauth2callback')}")


@application.route('/oauth2callback')
def oauth2callback():
    try:
        google.authorize_access_token()
        user_info = google.get('userinfo').json()
        email = user_info["email"]
        if not isinstance(email, str) or not email.strip() or user_info.get('email_verified') is not True:
            raise ValueError("Google did not return a verified email")
        picture = user_info.get("picture")
    except Exception as error:
        logger.exception(f"OAuth2 callback error {error}")
        return back_to_login("Sign-in failed. Please try again.")

    user = database.get_user(g.db, email=email)
    domain = getattr(appsettings, 'AUTO_APPROVE_DOMAIN', '')
    if domain and email.lower().endswith('@' + domain.lower()):
        if not user:
            database.add_user(g.db, email, None, picture)
        database.approve_user(g.db, email)
        user = database.get_user(g.db, email=email)
    if not user:
        register(email, picture)
        return back_to_login("Registration sent. You will get an email once an administrator approves it.")
    if user["authorized"] < 1:
        return back_to_login("Your account is not approved yet.")
    database.update_user(g.db, email, picture=picture)
    return login_response(email)


def register(email, picture):
    approval_token = helper.generate_token()
    if not database.add_user(g.db, email, approval_token, picture):
        return
    host = request.host_url.rstrip('/')
    body = (f"New user: {email}\n\n"
            f"Approve: {host}{safe_url_for('approve_user', email=email, token=approval_token)}\n"
            f"Or manage users here: {host}{safe_url_for('manage_users')}")
    for admin in database.get_users(g.db, authorized=2):
        try:
            helper.send_email(recipient=admin["email"], subject=f"New registration on {appsettings.APP_TITLE}",
                              body=body)
        except Exception as error:
            logger.exception(f"Could not notify admin {admin['email']}: {error}")


@application.route('/logout')
def logout():
    token = request.cookies.get('token')
    if token:
        database.revoke_token(g.db, token)
    session.clear()
    response = redirect(safe_url_for('login'))
    response.set_cookie('token', 'None', expires=0)
    return response


@application.route('/approve_user')
def approve_user():
    email = request.args.get('email')
    token = request.args.get('token')
    if not email or not token:
        return "Invalid request.", 400
    if not approve_and_notify(email, token):
        return "Invalid or expired approval token.", 403
    return f"User {email} approved.", 200, {"Content-Type": "text/plain; charset=utf-8"}


@application.route('/manage_users', methods=['GET'])
def manage_users():
    user = current_user()
    if not user:
        return redirect(safe_url_for('login'))
    if user["authorized"] < 2:
        return redirect(safe_url_for('index'))
    others = [u for u in database.get_users(g.db, 1) + database.get_users(g.db, 2)
              if u["email"].lower() != user["email"].lower()]
    return render('manage_users.html', user=user, pending=database.get_users(g.db, 0),
                  approved=sorted(others, key=lambda u: u["email"].lower()))


@application.route('/manage_users', methods=['POST'])
def manage_users_post():
    user = current_user()
    if not user or user["authorized"] < 2:
        return redirect(safe_url_for('index'))
    email = request.form.get('email')
    action = request.form.get('action')
    if email and email.lower() != user["email"].lower():
        if action == 'authorize':
            approve_and_notify(email)
        elif action == 'make_admin':
            target = database.get_user(g.db, email=email)
            if target and target['authorized'] == 1:
                database.update_user(g.db, email, authorized=2)
        elif action == 'remove':
            database.delete_user(g.db, email)
    return redirect(safe_url_for('manage_users'))


if __name__ == "__main__":
    application.run(debug=False, host="0.0.0.0", port=5000)
