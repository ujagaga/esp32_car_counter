# Car Counter web service

Flask app that shows the free parking spaces reported by the device, with the
time of the last update. Based on the public-service-info app: Google sign-in,
admin approval, user administration.

## Accounts

Users sign in with Google and wait for approval. Every admin gets an email
with a one-click approval link; the user gets an email once approved. Levels:
`0` pending, `1` user, `2` admin. `ADMIN_EMAIL` is seeded as the first admin.
Admins approve, promote and remove users at `/manage_users`.
If `AUTO_APPROVE_DOMAIN` is set (e.g. `"example.com"`), users whose email
ends with `@example.com` are approved at sign-in without admin approval or
emails; a removed user from that domain is approved again on the next sign-in.

In debug mode (`application.debug`), `/login` signs you in as
`local@localhost` with admin rights, without Google.

## Device API

The device uploads the count whenever it changes:

```sh
curl -X POST https://<your-host>/api/count \
  -H "Authorization: Bearer <DEVICE_TOKEN>" \
  -H "Content-Type: application/json" -d '{"device": "laser", "free": 3}'
```

`"device"` identifies the module (`"camera"` or `"laser"`; omitted defaults to `"camera"` for older camera firmware). Returns `{"free": 3, "updated_at": <unix time>, "device": "laser"}`; 403 for a wrong token, 400 for an invalid body or unknown device. The update time is when the server received the value.

From firmware v15 the body also has `"rev"` (the settings revision the device
has applied), `"settings"` (its current settings, only when they changed) and,
when asked, `"log"` and `"status"`. The reply then adds `"rev"`, `"settings"`
(changed fields to apply, while the device is behind) and `"send_log": true`
(an admin pressed **Request log**).

Admins change device settings at `/device` (count, LEDs, camera, detection,
Wi-Fi, upload URL/token) and read the device log there. A saved change gets the
next revision; the device applies it after its next upload (within 3 min) and
the server then drops it, since it may hold a Wi-Fi password. The device undoes
Wi-Fi or upload changes if no upload works with them for 10 minutes. Changing
the upload token there only makes sense together with `DEVICE_TOKEN`.

Signed-in users' pages read `GET /api/count` (same JSON plus the server's
`now`) every 10 seconds and show the time in the browser's time zone. The
device uploads at least every 3 minutes, so a dot before the time pulses green
while the last update is at most 7 minutes old and turns red otherwise.

## Setup

```sh
pip install flask flask-wtf requests
cp appsettings.py.example appsettings.py   # then fill it in
```

Save the Google OAuth client secrets as `client_secret.json`, with
`https://<your-host>/oauth2callback` registered as a redirect URI.
`appsettings.py`, `client_secret.json` and the database are git-ignored: this
repository is public. The SQLite database is created on first start.

## Running

```sh
python index.py                      # development, port 5000
gunicorn -w 2 index:application      # production
```

On CGI hosting, `cgi_serve.py` is the entry point. Apache does not pass the
`Authorization` header to CGI scripts by default, so add `CGIPassAuth On` to
`.htaccess`, or every device upload gets 403.
