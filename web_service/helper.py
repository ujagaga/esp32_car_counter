import logging
import secrets
import smtplib
from email.mime.text import MIMEText

import appsettings

logger = logging.getLogger(__name__)


def generate_token():
    return secrets.token_urlsafe(32)


def send_email(recipient, subject, body):
    msg = MIMEText(body, 'plain')
    msg['From'] = appsettings.SMTP_USER
    msg['To'] = recipient
    msg['Subject'] = subject
    logger.info(f"Sending email to: {recipient}")
    with smtplib.SMTP(appsettings.SMTP_SERVER, appsettings.SMTP_PORT, timeout=30) as server:
        server.ehlo()
        server.starttls()
        server.login(appsettings.SMTP_USER, appsettings.SMTP_PASS)
        server.sendmail(appsettings.SMTP_USER, recipient, msg.as_string())
