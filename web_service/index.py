#!/usr/bin/env python3
"""
Car counter web service: shows the free parking spaces uploaded by the device
to approved Google users. pip install flask flask-wtf requests
"""

import hmac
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
    return render('home.html', user=user)


@application.route('/api/count', methods=['GET'])
def get_count():
    if not current_user():
        return jsonify(error="Sign in required"), 401
    # Server time lets the page judge how old the update is without trusting the viewer's clock.
    return jsonify({"free": None, "updated_at": None, **(database.get_count(g.db) or {}), "now": int(time.time())})


@application.route('/api/count', methods=['POST'])
@csrf.exempt
def post_count():
    """Device upload: Authorization: Bearer <DEVICE_TOKEN>, JSON body {"free": <int>}."""
    auth = request.headers.get('Authorization', '')
    if not hmac.compare_digest(auth.encode(), f"Bearer {appsettings.DEVICE_TOKEN}".encode()):
        return jsonify(error="Forbidden"), 403
    body = request.get_json(silent=True)
    free = body.get('free') if isinstance(body, dict) else None
    if not isinstance(free, int) or isinstance(free, bool) or not 0 <= free <= 999:
        return jsonify(error='Expected JSON {"free": <integer 0-999>}'), 400
    database.set_count(g.db, free)
    return jsonify(database.get_count(g.db))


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
