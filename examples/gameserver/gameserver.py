from functools import lru_cache
from math import asin, cos, floor, isfinite, radians, sin, sqrt

from datadivr import BackgroundTasks, app
from datadivr.handlers.registry import HandlerType, websocket_handler
from datadivr.transport.messages import create_message, send_message
from datadivr.transport.models import WebSocketMessage
from datadivr.transport.server import clients, get_client_state, update_client_state
from datadivr.utils.logging import get_logger, setup_logging
from fastapi.responses import HTMLResponse, RedirectResponse, Response
from fastapi.staticfiles import StaticFiles
from fastapi.templating import Jinja2Templates
import asyncio
import base64
import hashlib
import hmac
import html
import json
import random
import re
import secrets
import shutil
import string
import time
from fastapi import File, Form, UploadFile, Request, HTTPException, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse
from fastapi import BackgroundTasks as FABackgroundTask
from fastapi_mail import FastMail, MessageSchema, ConnectionConfig, MessageType
from pydantic import EmailStr, BaseModel, ValidationError

# Initialize logging first, before getting the logger
setup_logging()
logger = get_logger(__name__)



import os


from dotenv import load_dotenv
load_dotenv()

global taskdata
taskdata = {"tasks":[]}
serverURL = ""
serverWS = ""
localserver = True

storage_path = os.getenv("PERSISTANT_PATH", "examples/gameserver/")

### ADMIN
# No default: if ADMIN_TOKEN is not set, the admin endpoints are disabled.
ADMIN_TOKEN = os.getenv("ADMIN_TOKEN", "")
if not ADMIN_TOKEN:
    logger.warning("ADMIN_TOKEN is not set - admin endpoints are disabled")

# Secret used to sign login tokens. If unset, a random one is generated per
# process, which logs everyone out on restart.
SESSION_SECRET = os.getenv("SESSION_SECRET") or secrets.token_hex(32)
SESSION_MAX_AGE = 60 * 60 * 24 * 30  # 30 days

userskin_path = ""
tasks_path = ""
tracks_path = ""

if storage_path != "examples/gameserver/":
    localserver = False
print("we use:", storage_path)

if localserver:
    userskin_path = "userskins"
else:
    userskin_path = os.path.join(storage_path, "userskins")

tasks_path =  os.path.join(storage_path,  'tasks') 
tracks_path = os.path.join(storage_path,  'tracks') 

# debug open /storage, list all files, print
persistantFiles = os.listdir(storage_path)
print(persistantFiles)
if "users.json" not in persistantFiles:
    print("not found")
    with open(os.path.join(storage_path, 'users.json'), 'w') as f:
        data = {"users":[]}
        json.dump(data, f)

if os.path.isdir(userskin_path):
    print(os.listdir(userskin_path))
else:
    print("Skins Doesn't exists")
    os.mkdir(userskin_path)

# Skin for users who sign up without a picture. Copied at startup because in
# production userskins/ lives on the persistent disk, not in the repo.
DEFAULT_SKIN = "default.png"
if not os.path.exists(os.path.join(userskin_path, DEFAULT_SKIN)):
    shutil.copyfile("static/images/default_skin.png", os.path.join(userskin_path, DEFAULT_SKIN))


    #os.mkdir(tasks_path)
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
source_tasks = os.path.join(BASE_DIR, "tasks")
# Read straight from the repo (not copied to the persistent disk), so a deploy updates them
presets_path = os.path.join(BASE_DIR, "presets")
if not os.path.exists(tasks_path) or not os.listdir(tasks_path):
    print("tasks missing or empty → copying files")
    os.makedirs(tasks_path, exist_ok=True)
    shutil.copytree(source_tasks, tasks_path, dirs_exist_ok=True)
    print("after copy:", os.listdir(tasks_path))
else:
    print("tasks already exist:", os.listdir(tasks_path))

print("SOURCE:", source_tasks)
print("SOURCE EXISTS:", os.path.exists(source_tasks))
print("DEST:", tasks_path)


if os.path.isdir(tracks_path):
    print(os.listdir(tracks_path))
else:
    print("tasks Doesn't exists")
    os.mkdir(tracks_path)

print("Serving userskins from:", userskin_path)
print("Absolute path:", os.path.abspath(userskin_path))
print("Files:", os.listdir(userskin_path))


if localserver:
    serverURL = "http://127.0.0.1:8765"
    serverWS = "ws://localhost:8765/ws"
else:
    serverURL = "https://cloudbase.lab.lbi-netmed.com"
    serverWS = "wss://cloudbase.lab.lbi-netmed.com/ws"

# Address to listen on. Local mode defaults to this machine only; set
# HOST=0.0.0.0 to make the local test server reachable from your network.
HOST = os.getenv("HOST", "127.0.0.1" if localserver else "0.0.0.0")
PORT = int(os.getenv("PORT", "8765"))


def server_urls(request: Request) -> tuple[str, str]:
    """(http base URL, websocket URL) for links in pages.
    Local mode uses the address the browser actually connected to, so the pages
    also work from other computers on the network; production uses the fixed domain."""
    if not localserver:
        return serverURL, serverWS
    base = str(request.base_url).rstrip("/")
    ws = ("wss" + base[5:] if base.startswith("https") else "ws" + base[4:]) + "/ws"
    return base, ws

app.mount("/static", StaticFiles(directory="static"), name="static")
app.mount("/userskins", StaticFiles(directory=userskin_path), name="userskins")
templates = Jinja2Templates(directory="templates")

#task_dir = os.path.join(os.path.dirname(__file__),  'tasks')
taskfiles = os.listdir(tasks_path)

'''
for t in taskfiles:
    with open(tasks_path +'/' + t, 'r', encoding='utf-8') as f:
        #global userdb 
        thistask = json.load(f)
        if "track" not in thistask:
            thistask["track"] = 'none'
        if "tracks" not in thistask:
            thistask["tracks"] = []
        #print(thistask)

        taskdata["tasks"].append(thistask)
        f.close()
'''
def id_generator(size=6, chars=string.ascii_uppercase + string.digits):
    return ''.join(secrets.choice(chars) for _ in range(size))


### USERS / PASSWORDS
USERS_FILE = os.path.join(storage_path, "users.json")
PBKDF2_ITERATIONS = 200_000
HASH_PREFIX = "pbkdf2_sha256"


def hash_password(pw) -> str:
    salt = secrets.token_hex(16)
    digest = hashlib.pbkdf2_hmac("sha256", str(pw).encode("utf-8"), salt.encode("ascii"), PBKDF2_ITERATIONS)
    return f"{HASH_PREFIX}${PBKDF2_ITERATIONS}${salt}${digest.hex()}"


def is_hashed(stored) -> bool:
    return isinstance(stored, str) and stored.startswith(HASH_PREFIX + "$")


def verify_password(pw, stored) -> bool:
    if pw is None or stored is None:
        return False
    if not is_hashed(stored):
        # legacy plaintext entry (migrated at startup, kept as a fallback)
        return hmac.compare_digest(str(pw), str(stored))
    try:
        _, iterations, salt, expected = stored.split("$")
        digest = hashlib.pbkdf2_hmac("sha256", str(pw).encode("utf-8"), salt.encode("ascii"), int(iterations))
    except (ValueError, TypeError):
        return False
    return hmac.compare_digest(digest.hex(), expected)


def load_userdb(strict: bool = False):
    """strict=True raises instead of returning an empty DB; use it before writing,
    so a read error can never overwrite users.json with an empty list."""
    try:
        with open(USERS_FILE, "r", encoding="utf-8") as f:
            data = json.load(f)
        if isinstance(data, dict) and isinstance(data.get("users"), list):
            return data
        raise ValueError("users.json has no 'users' list")
    except (OSError, ValueError):
        if strict:
            raise
        logger.exception("Could not read users.json")
    return {"users": []}


def save_userdb(data) -> None:
    # write to a temp file and swap, so a crash never leaves a half-written users.json
    tmp = USERS_FILE + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
    os.replace(tmp, USERS_FILE)


def migrate_plaintext_passwords() -> None:
    try:
        data = load_userdb(strict=True)
    except (OSError, ValueError):
        logger.exception("Skipping password migration: users.json unreadable")
        return
    changed = 0
    for user in data["users"]:
        if "pw" in user and not is_hashed(user["pw"]):
            user["pw"] = hash_password(user["pw"])
            changed += 1
    if changed:
        save_userdb(data)
        logger.info("Hashed plaintext passwords in users.json", count=changed)


migrate_plaintext_passwords()


def public_user(user: dict) -> dict:
    """User fields that are safe to send to the browser (no password / email)."""
    return {k: v for k, v in user.items() if k not in ("pw", "email")}


def searchUser(name, pw):
    userdb = load_userdb()
    for user in userdb["users"]:
        if user.get("name") == name and verify_password(pw, user.get("pw")):
            return user
    return None


### LOGIN TOKENS
# The Unreal in-game browser can't keep cookies, so the map page carries a signed,
# expiring token in its URL (?t=...) instead of the password. The signature also
# covers the user's password hash, so changing/resetting the password kills old links.
def _token_sig(payload: str, pw_hash) -> str:
    msg = f"{payload}|{pw_hash}".encode("utf-8")
    return hmac.new(SESSION_SECRET.encode(), msg, hashlib.sha256).hexdigest()


def make_token(user: dict) -> str:
    expires = str(int(time.time()) + SESSION_MAX_AGE)
    payload = f"{user['name']}|{expires}"
    raw = f"{payload}|{_token_sig(payload, user.get('pw'))}"
    return base64.urlsafe_b64encode(raw.encode("utf-8")).decode("ascii").rstrip("=")


def read_token(token) -> dict | None:
    """Return the user for a valid, unexpired token, else None."""
    if not token:
        return None
    try:
        raw = base64.urlsafe_b64decode(token + "=" * (-len(token) % 4)).decode("utf-8")
        name, expires, sig = raw.rsplit("|", 2)
    except (ValueError, UnicodeDecodeError):
        return None
    if not expires.isdigit() or int(expires) < time.time():
        return None
    user = getUser(name)
    if user is None:
        return None
    if not hmac.compare_digest(sig, _token_sig(f"{name}|{expires}", user.get("pw"))):
        return None
    return user


### ADMIN AUTH / FILE NAME SAFETY
def require_admin(token: str) -> None:
    if not ADMIN_TOKEN or not hmac.compare_digest(str(token), ADMIN_TOKEN):
        raise HTTPException(status_code=401, detail="Unauthorized")


SKIN_EXTENSIONS = {".png", ".jpg", ".jpeg"}
MAX_SKIN_BYTES = 10 * 1024 * 1024


def safe_name_part(value) -> str:
    """Make one piece of a track file name safe (no path separators or '..')."""
    return "".join(c if c.isalnum() or c in "-. " else "-" for c in str(value)).strip(". ")


def safe_filename(name) -> str:
    """Reduce a client-supplied file name to a bare name inside the target folder."""
    base = os.path.basename(str(name or "").replace("\\", "/"))
    if base in ("", ".", "..") or base.startswith("."):
        raise HTTPException(status_code=400, detail="Invalid file name")
    return base

def getUser(name):
    userdb = load_userdb()
    for user in userdb["users"]:
        if user["name"] == name:
            return user
    return None


def reload_tasks():
    taskdata["tasks"] = []
    
    for t in os.listdir(tasks_path):
        with open(os.path.join(tasks_path, t), 'r', encoding='utf-8') as f:
            thistask = json.load(f)

            if "track" not in thistask:
                thistask["track"] = 'none'
            if "tracks" not in thistask:
                thistask["tracks"] = []

            taskdata["tasks"].append(thistask)
     

# example messages
# {"event_name": "GAMESERVER_SET_NAME", "to": "others", "payload": {"name": "CLI" } }
# {"event_name": "GAMESERVER_INFO_UPDATE", "to": "others", "payload": {"latitude": 48.23747967660676, "longitude": 16.416320800781254, "altitude": 500, "direction": 90}}


### LIVE RACE AND FREE FLY WEATHER
# Every 2 hours (at even UTC hours) the server picks a random task for the live race. Everyone in
# free fly gets the weather of the same task. "time" (start time) belongs to the weather because
# the weather curves run over the day.
LIVE_RACE_SECONDS = 2 * 60 * 60
WEATHER_KEYS = ("wdescription", "time", "winddir", "beziers", "cloudtresh", "turbulence", "tdiam",
                "cloudbase", "cloudtops", "fog")
# Used if the task that free fly is based on does not exist on this server
FREEFLY_FALLBACK = {"name": "Free fly", "description": "", "aircraft": "Glider", "cylinder": [],
                    "tofflat": 47.46238035234505, "tofflon": 13.297448595096343}
live_race = {"slot": -1, "task": ""}
# Playable area of the map, same as the red rectangle in client.html, taskcreator.html and minimap.html
PLAY_AREA_LAT = (46.978, 47.566)
PLAY_AREA_LON = (12.480, 13.641)


def inside_play_area(task: dict) -> bool:
    """True if the takeoff and all turnpoints are inside the playable area."""
    try:
        points = [(task["tofflat"], task["tofflon"])] + [(c["lat"], c["lon"]) for c in task.get("cylinder") or []]
        return all(
            PLAY_AREA_LAT[0] <= float(lat) <= PLAY_AREA_LAT[1] and PLAY_AREA_LON[0] <= float(lon) <= PLAY_AREA_LON[1]
            for lat, lon in points
        )
    except (KeyError, TypeError, ValueError):
        return False


def shuffled_task(slot: int, names: list[str]) -> str:
    """Random task for a 2-hour slot: every task comes once before any repeats, and never twice in
    a row. Depends only on the slot and the names, so a restart picks the same one again."""
    names = sorted(names)
    if len(names) <= 2:
        return names[slot % len(names)]

    def order(cycle: int) -> list[str]:
        return random.Random(cycle).sample(names, len(names))

    cycle, index = divmod(slot, len(names))
    tasks = order(cycle)
    if tasks[0] == order(cycle - 1)[-1]:
        tasks[0], tasks[1] = tasks[1], tasks[0]
    return tasks[index]


def pick_live_task() -> dict | None:
    """The current live race from the loaded tasks. Kept for the whole slot, so uploading a task
    does not change a running race."""
    with_weather = {t["name"]: t for t in taskdata["tasks"] if t.get("name") and t.get("beziers")}
    # a race needs turnpoints, all inside the playable area; without such a task there is still a
    # race (and weather for free fly)
    races = {name: t for name, t in with_weather.items() if t.get("cylinder")}
    candidates = {name: t for name, t in races.items() if inside_play_area(t)} or races or with_weather
    if not candidates:
        return None
    slot = int(time.time()) // LIVE_RACE_SECONDS
    if live_race["slot"] != slot or live_race["task"] not in candidates:
        live_race["slot"] = slot
        live_race["task"] = shuffled_task(slot, list(candidates))
        logger.info("Live race", task=live_race["task"])
    return candidates[live_race["task"]]


def live_race_seconds_left() -> int:
    return LIVE_RACE_SECONDS - int(time.time()) % LIVE_RACE_SECONDS


def with_freefly_weather(task: dict) -> dict:
    """Copy of the task with the weather of the live race."""
    source = pick_live_task()
    if source is None:
        logger.warning("No task with weather found for free fly")
        return dict(task)
    # drop all weather of the task first, so a field missing in the source is not mixed in
    result = {k: v for k, v in task.items() if k not in WEATHER_KEYS}
    result.update({k: source[k] for k in WEATHER_KEYS if k in source})
    result.setdefault("wdescription", "")
    return result


def is_within_range(lat1: float, lon1: float, lat2: float, lon2: float, max_range_km: float = 100.0) -> bool:
    """
    Determine if two geographical points are within a specified range.

    This function calculates the great-circle distance between two points
    on the Earth's surface given their latitude and longitude in degrees.
    It returns True if the distance is less than or equal to the specified
    maximum range in kilometers.

    Parameters:
    - lat1 (float): Latitude of the first point in degrees.
    - lon1 (float): Longitude of the first point in degrees.
    - lat2 (float): Latitude of the second point in degrees.
    - lon2 (float): Longitude of the second point in degrees.
    - max_range_km (float): Maximum range in kilometers. Default is 10.0 km.

    Returns:
    - bool: True if the distance between the two points is within the specified range, False otherwise.
    """
    lat1, lon1 = radians(lat1), radians(lon1)
    lat2, lon2 = radians(lat2), radians(lon2)
    R = 6371.0
    dlat = lat2 - lat1
    dlon = lon2 - lon1
    a = sin(dlat / 2) ** 2 + cos(lat1) * cos(lat2) * sin(dlon / 2) ** 2
    c = 2 * asin(sqrt(a))
    distance = R * c
    return distance <= max_range_km

print(f"Current Working Directory: {os.getcwd()}")
print(f"Does .env exist here? {os.path.exists('.env')}")
if not os.getenv("MAIL_PASSWORD"):
    logger.warning("MAIL_PASSWORD is not set - sign-up and password reset emails will fail")

conf = ConnectionConfig(
    MAIL_USERNAME = "sepppCloudbase@gmail.com",
    MAIL_PASSWORD = os.getenv("MAIL_PASSWORD"),
    MAIL_FROM = "noreply@cloudbase.com",
    MAIL_PORT = 587,
    MAIL_SERVER = "smtp.gmail.com",
    MAIL_STARTTLS = True,
    MAIL_SSL_TLS = False,
    USE_CREDENTIALS = True,
    VALIDATE_CERTS = True
)

class EmailSchema(BaseModel):
    email: EmailStr


async def send_html_mail(recipient: str, subject: str, body: str) -> bool:
    """Send one mail; returns False (and logs) if it could not be sent."""
    try:
        await FastMail(conf).send_message(
            MessageSchema(subject=subject, recipients=[recipient], body=body, subtype=MessageType.html)
        )
    except Exception:
        logger.exception("Sending email failed", subject=subject)
        return False
    return True


def find_user_by_email(userdb: dict, name, email: str) -> dict | None:
    for u in userdb["users"]:
        if u.get("name") == name and u.get("email") and str(u["email"]).lower() == email.lower():
            return u
    return None


@app.post("/send-password")
async def send_password_email(request: Request, user: EmailSchema, background_tasks: FABackgroundTask):
    # Passwords are stored hashed, so we can't send the old one: if name and
    # email match, set a new random password and email that instead.
    thisuser = await request.json()
    name = thisuser.get("name")

    try:
        users = load_userdb(strict=True)
    except (OSError, ValueError):
        raise HTTPException(status_code=500, detail="User database error")
    match = find_user_by_email(users, name, str(user.email))

    if match is not None:
        new_password = id_generator()
        body = f"""
        <p>Hi {html.escape(str(name))},</p>
        <p>Your password has been reset. Your new password is: <strong>{new_password}</strong></p>
        """
        # send first and only store the new password once the mail went out,
        # otherwise a mail failure would lock the user out
        if not await send_html_mail(user.email, "Your New Password", body):
            return {"message": "Could not send the email, please try again later"}
        # reload: other users may have signed up while the mail was being sent
        try:
            users = load_userdb(strict=True)
        except (OSError, ValueError):
            raise HTTPException(status_code=500, detail="User database error")
        match = find_user_by_email(users, name, str(user.email))
        if match is not None:
            match["pw"] = hash_password(new_password)
            save_userdb(users)

    # same answer either way, so this can't be used to probe names/emails
    return {"message": "If the name and email match an account, an email with a new password has been sent"}


@app.get("/forgot")
async def newaccount(request: Request):
    return templates.TemplateResponse(request, "resetPW.html", {"json_data":  {"tasks":taskfiles, "serverURL":server_urls(request)[0]}})












@app.get("/admin/download_users")
async def download_users(token: str = ""):
    require_admin(token)

    file_path = USERS_FILE

    if not os.path.isfile(file_path):
        raise HTTPException(status_code=404, detail="users.json not found")

    return FileResponse(
        path=file_path,
        filename="users.json",
        media_type="application/json"
    )

@app.post("/pw")
async def check_pw(request: Request, response: Response):
    userdb = load_userdb()

    thisuser = await request.json()
    name = thisuser.get("name")
    pw = thisuser.get("pw")

    print("LOGIN REQUEST:", name)

    for user in userdb["users"]:
        if user.get("name") == name:
            if verify_password(pw, user.get("pw")):
                # hand back a signed login token; the page puts it in the map URL instead of the password
                return {"message": "CORRECT", "data": {"name": name, "token": make_token(user)}}
            else:
                return {"message": "WRONG PW"}

    return {"message": f"NO USER CALLED {name}"}


@app.get("/admin", response_class=HTMLResponse)
async def admin_panel(request: Request, token: str = ""):
    require_admin(token)

    files = os.listdir(tasks_path)
    # token already matched ADMIN_TOKEN, but escape it anyway before putting it in HTML/JS
    token_attr = html.escape(token, quote=True)
    token_js = json.dumps(token).replace("<", "\\u003c")

    page = f"""
    <html>
    <head>
        <title>Admin Panel</title>
        <link rel="stylesheet" href="/static/cloudbase.css">
    </head>
    <body>
        <div class="panel formpage">
        <h1 class="bar yellow">ADMIN PANEL</h1>
        <h2>User Data</h2>

        <button onclick="downloadUsers()">Download users.json</button>
        <h2>Upload Task</h2>
        <form action="/admin/upload_task?token={token_attr}" method="post" enctype="multipart/form-data">
            <input type="file" name="file" accept=".json" required>
            <button type="submit">Upload</button>
        </form>

        <h2>Existing Tasks</h2>
    """

    for f in files:
        page += f"""
        <div class="task">
            {html.escape(f)}
            <form style="display:inline;" action="/admin/delete_task?token={token_attr}" method="post">
                <input type="hidden" name="filename" value="{html.escape(f, quote=True)}">
                <button type="submit">Delete</button>
            </form>
        </div>
        """

    page += f"""
        </div>
    </body>
    <script>
        const TOKEN = {token_js};

        function downloadUsers() {{
            const url = `/admin/download_users?token=${{encodeURIComponent(TOKEN)}}`;

            const a = document.createElement("a");
            a.href = url;
            a.download = "users.json";
            document.body.appendChild(a);
            a.click();
            a.remove();
        }}
    </script>
    </html>
    """

    return HTMLResponse(content=page)
@app.post("/admin/delete_task")
async def delete_task(filename: str = Form(...), token: str = ""):
    require_admin(token)

    filename = safe_filename(filename)
    file_path = os.path.join(tasks_path, filename)

    if not os.path.isfile(file_path):
        raise HTTPException(status_code=404, detail="File not found")

    os.remove(file_path)
    reload_tasks()
    return {"message": f"{filename} deleted"}



@app.post("/admin/upload_task")
async def upload_task(file: UploadFile = File(...), token: str = ""):
    require_admin(token)

    filename = safe_filename(file.filename)
    if not filename.endswith(".json"):
        raise HTTPException(status_code=400, detail="Only JSON files allowed")

    file_path = os.path.join(tasks_path, filename)

    try:
        content = await file.read()

        # validate JSON
        json.loads(content)

        with open(file_path, "wb") as f:
            f.write(content)

    except Exception as e:
        raise HTTPException(status_code=500, detail=str(e))
    reload_tasks()
    return {"message": f"{filename} uploaded"}
@app.post("/upload")
async def upload(
    response: Response,
    file: UploadFile | None = File(None),
    myjson: str = Form(...)
):
    try:
        userdb = load_userdb(strict=True)
    except (OSError, ValueError):
        raise HTTPException(status_code=500, detail="User database error")

    thisuser = json.loads(myjson)
    username = thisuser.get("name")

    if not isinstance(username, str) or not username.strip():
        raise HTTPException(status_code=400, detail="Missing username")

    try:
        email = str(EmailSchema(email=thisuser.get("email")).email)
    except ValidationError:
        raise HTTPException(status_code=400, detail="Please enter a valid email address")

    print("NEW USER REQUEST:", username)

    if any(u.get("name") == username for u in userdb["users"]):
        return {"message": "user exists"}

    # save the uploaded skin, if any; never overwrite someone else's file
    skin_name = DEFAULT_SKIN
    skin_file = None
    if file is not None and file.filename:
        skin_name = safe_filename(file.filename)
        if os.path.splitext(skin_name)[1].lower() not in SKIN_EXTENSIONS:
            raise HTTPException(status_code=400, detail="Skin must be a .png or .jpg image")
        content = await file.read(MAX_SKIN_BYTES + 1)
        if len(content) > MAX_SKIN_BYTES:
            raise HTTPException(status_code=400, detail="Skin file is too large")
        os.makedirs(userskin_path, exist_ok=True)
        if os.path.exists(os.path.join(userskin_path, skin_name)):
            skin_name = f"{id_generator()}_{skin_name}"
        skin_file = os.path.join(userskin_path, skin_name)
        try:
            with open(skin_file, "wb") as f:
                f.write(content)
        except Exception as e:
            raise HTTPException(status_code=500, detail=f"File upload failed: {str(e)}")

    def discard_skin() -> None:
        if skin_file and os.path.exists(skin_file):
            os.remove(skin_file)

    # The password only goes out by email, so create the account only once the
    # mail was sent; otherwise the name would be taken by an account nobody can use.
    password = id_generator()
    body = f"""
    <p>Hi {html.escape(username)},</p>
    <p>Welcome to Cloudbase! Your password is: <strong>{password}</strong></p>
    """
    if not await send_html_mail(email, "Your Cloudbase account", body):
        discard_skin()
        raise HTTPException(status_code=502, detail="Could not send the email, please try again later")

    # reload: another user may have signed up while the mail was being sent
    try:
        userdb = load_userdb(strict=True)
    except (OSError, ValueError):
        discard_skin()
        raise HTTPException(status_code=500, detail="User database error")
    if any(u.get("name") == username for u in userdb["users"]):
        discard_skin()
        return {"message": "user exists"}

    # only the hash of the generated password is stored
    thisuser["email"] = email
    thisuser["pw"] = hash_password(password)
    thisuser["tex"] = skin_name
    userdb["users"].append(thisuser)

    try:
        save_userdb(userdb)
    except Exception as e:
        discard_skin()
        raise HTTPException(status_code=500, detail=f"Failed to save user: {str(e)}")

    return {
        "message": f"Welcome {username}! Your password has been sent to {email}"
    }

# HTML ROUTE
@app.get("/createAccount")
async def newaccount(request: Request):
    return templates.TemplateResponse(request, "upload.html", {"json_data":  {"tasks":taskfiles, "serverURL":server_urls(request)[0]}})

@app.get("/clients")
async def showclients():
    #print("clients:", clients)
    return json.dumps(clients)

@app.get("/presets")
def aircraft_presets() -> dict[str, dict[str, dict]]:
    """Aircraft presets for the free fly section: {folder: {preset name: parameters}}.
    One folder per aircraft in presets/, one .json per preset, as saved by the task creator."""
    presets: dict[str, dict[str, dict]] = {}
    if not os.path.isdir(presets_path):
        return presets
    for folder in sorted(os.listdir(presets_path)):
        folder_path = os.path.join(presets_path, folder)
        if not os.path.isdir(folder_path):
            continue
        presets[folder] = {}
        for filename in sorted(os.listdir(folder_path), key=str.lower):
            name, ext = os.path.splitext(filename)
            if ext.lower() != ".json":
                continue
            try:
                with open(os.path.join(folder_path, filename), "r", encoding="utf-8-sig") as f:
                    params = json.load(f)
            except (OSError, ValueError):
                logger.exception("Skipping unreadable preset", folder=folder, file=filename)
                continue
            if isinstance(params, dict) and params:
                presets[folder][name] = params
    return presets


def map_url(request: Request, user: dict) -> str:
    return f"{server_urls(request)[0]}/cloudbase1337?t={make_token(user)}"


@app.get("/cloudbase1337", response_class=HTMLResponse)
async def multiplayermap(request: Request, t: str = ""):
    taskfiles = os.listdir(tasks_path)
    thisuser = read_token(t)
    if thisuser is None:
        return templates.TemplateResponse(request, "login.html", {"json_data":  {"tasks":taskfiles, "serverURL":server_urls(request)[0]}})
    user = public_user(thisuser)
    user["token"] = t
    return templates.TemplateResponse(request, "client.html", {"json_data": {"tasks":taskfiles, "user":user, "livetask":5, "serverURL":server_urls(request)[0], "serverWS":server_urls(request)[1]}})


@app.get("/cloudbase1337/{name}/{pw}", response_class=HTMLResponse)
async def multiplayermap_legacy(request: Request, name: str, pw: str):
    """Old link format with the password in the URL. Kept so existing links/clients
    still work (the engine logs in with it on start): check the password once, then go to the
    token URL. This is a small page instead of a redirect, so the password can be handed to the
    map page inside the browser; the map page passes it back to the engine."""
    thisuser = searchUser(name, pw)
    if thisuser is None:
        return RedirectResponse(url=f"{server_urls(request)[0]}/cloudbase1337", status_code=303)
    # "<" is escaped so that a name can't close the script tag
    name_js, pw_js, url_js = (json.dumps(v).replace("<", "\\u003c") for v in (name, pw, map_url(request, thisuser)))
    return HTMLResponse(
        f'''<script src="/static/loginHandoff.js"></script>
<script>rememberLogin({name_js}, {pw_js}); window.location.replace({url_js});</script>''',
        headers={"Cache-Control": "no-store"},
    )


### SHARED MAP
# Data of the game that all logged in users edit together on /mapeditor. The layers:
#   "wind":     valley wind arrows {"id", "lat", "lon" (its middle), "dir" (degrees, where the wind blows to), "km" (length = strength)}
#   "airspace": {"id", "name", "low", "up" (meters above sea level), "comment", "points": [[lat, lon], ...]},
#               the original ones also have "fixed": true, their shape can't be changed and they can't be deleted
#   "takeoff", "landing" (paragliding), "airfield": {"id", "name", "lat", "lon", "comment"}
#   "turbulence" (dangerous areas), "convergence" (lift where valley winds meet): {"id", "name", "comment", "points"}
# plus "by" and "at" (who changed it last, unix time) once somebody changed it.
# The page has its own websocket: edits must not go to the game clients on /ws, and that one
# prints every message (the first message here holds the login token).
MAP_LAT, MAP_LON = (40.0, 50.0), (3.0, 19.0)
ARROW_KM = (0.05, 5.0)
MAX_ALTITUDE = 20000
MAX_AREA_POINTS = 500
MAX_COMMENT = 500
MAX_WAITING_MESSAGES = 1000  # a browser that is this far behind is disconnected and loads everything again


def number_in(value, limits: tuple[float, float]) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and isfinite(value) and limits[0] <= value <= limits[1]


def check_arrow(sent: dict) -> dict | None:
    """The values of an arrow sent by a page, or None if one is missing or wrong."""
    if not (number_in(sent.get("lat"), MAP_LAT) and number_in(sent.get("lon"), MAP_LON)
            and number_in(sent.get("dir"), (-360, 720)) and number_in(sent.get("km"), ARROW_KM)):
        return None
    return {"lat": round(sent["lat"], 5), "lon": round(sent["lon"], 5), "dir": round(sent["dir"] % 360, 1) % 360, "km": round(sent["km"], 3)}


def clean_name(name) -> str:
    """The map pages, also the ones in the game, put names into their HTML: no tags. Empty if it is not usable."""
    if not isinstance(name, str):
        return ""
    return " ".join("".join(c for c in name if c.isprintable() and c not in "<>&").split())[:60]


def clean_comment(comment: str) -> str:
    """Any text: pages have to show it as text (airspace_js escapes it)."""
    return "".join(c for c in comment.replace("\r\n", "\n") if c.isprintable() or c == "\n").strip()[:MAX_COMMENT]


def check_place(sent: dict) -> dict | None:
    """The values of a takeoff, landing or airfield sent by a page, or None if one is missing or wrong."""
    name, comment = clean_name(sent.get("name")), sent.get("comment", "")
    if not name or not isinstance(comment, str) or not number_in(sent.get("lat"), MAP_LAT) or not number_in(sent.get("lon"), MAP_LON):
        return None
    return {"name": name, "lat": round(sent["lat"], 5), "lon": round(sent["lon"], 5), "comment": clean_comment(comment)}


def check_area(sent: dict) -> dict | None:
    """The values of an area sent by a page, or None if one is missing or wrong."""
    name, points, comment = clean_name(sent.get("name")), sent.get("points"), sent.get("comment", "")
    if not name or not isinstance(comment, str) or not isinstance(points, list) or not 3 <= len(points) <= MAX_AREA_POINTS:
        return None
    if not all(isinstance(p, list) and len(p) == 2 and number_in(p[0], MAP_LAT) and number_in(p[1], MAP_LON) for p in points):
        return None
    return {"name": name, "comment": clean_comment(comment), "points": [[round(lat, 5), round(lon, 5)] for lat, lon in points]}


def check_airspace(sent: dict) -> dict | None:
    """Same for an airspace: an area with altitudes."""
    area = check_area(sent)
    if area is None or not number_in(sent.get("low"), (0, MAX_ALTITUDE)) or not number_in(sent.get("up"), (0, MAX_ALTITUDE)):
        return None
    low, up = round(sent["low"]), round(sent["up"])
    return {**area, "low": low, "up": up} if low < up else None


class MapLayer:
    """Items that are edited on the shared map, saved in <name>.json on the persistent disk."""

    def __init__(self, name: str, check, max_items: int):
        self.check, self.max_items = check, max_items
        self.file = os.path.join(storage_path, name + ".json")
        self.log = os.path.join(storage_path, name + "_log.jsonl")  # every change with the old values, to restore items
        # An unreadable file raises: starting with the original data instead would overwrite all edits
        if not os.path.exists(self.file):
            shutil.copyfile(os.path.join(BASE_DIR, name + "_start.json"), self.file)
        with open(self.file, "r", encoding="utf-8") as f:
            data = json.load(f)
        self.next_id: int = data["next_id"]
        self.items: dict[int, dict] = {item["id"]: item for item in data["items"]}

    def change(self, action, sent, user: str) -> dict | None:
        """Apply and save one edit ("add", "set" or "delete"). Returns the message for all pages, None if it is not valid.
        The last edit of an item wins; no await in here, so two edits can't mix."""
        if action not in ("add", "set", "delete") or not isinstance(sent, dict):
            return None
        old = new = None
        number, next_id = self.next_id, self.next_id
        if action == "add":
            next_id += 1
            if len(self.items) >= self.max_items:
                return None
        else:
            number = sent.get("id")
            old = self.items.get(number) if isinstance(number, int) else None
            if old is None:  # somebody else deleted it
                return None
        fixed = {"points": old["points"], "fixed": True} if old and old.get("fixed") else {}
        if action == "delete" and fixed:
            return None
        if action != "delete":
            values = self.check(sent)
            if values is None:
                return None
            new = {"id": number, **values, **fixed, "by": user, "at": int(time.time())}
        items = {k: item for k, item in self.items.items() if k != number}
        if new:
            items[number] = new
        with open(self.log, "a", encoding="utf-8") as f:
            f.write(json.dumps({"at": int(time.time()), "by": user, "action": action, "old": old, "new": new}) + "\n")
        tmp = self.file + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write(json.dumps({"next_id": next_id, "items": list(items.values())}))
        os.replace(tmp, self.file)
        self.items, self.next_id = items, next_id  # only after saving, so the pages never show an edit that is lost
        return {"type": action, "item": new or {"id": number}, "by": user}


map_layers = {"wind": MapLayer("valleywind", check_arrow, 30000), "airspace": MapLayer("airspaces", check_airspace, 3000),
              "takeoff": MapLayer("takeoffs", check_place, 10000), "landing": MapLayer("landings", check_place, 10000),
              "airfield": MapLayer("airfields", check_place, 5000),
              "turbulence": MapLayer("turbulence", check_area, 3000), "convergence": MapLayer("convergence", check_area, 3000)}
map_queues: dict[WebSocket, asyncio.Queue] = {}  # connected pages and the messages they still have to get
map_names: dict[WebSocket, str] = {}


def send_to_maps(message: dict, only: WebSocket | None = None) -> None:
    for page, queue in list(map_queues.items()):
        if only is None or page is only:
            full = queue.full()
            if full:
                queue.get_nowait()  # makes room for the None, which closes the connection
            queue.put_nowait(None if full else message)


def send_map_users() -> None:
    send_to_maps({"type": "users", "names": sorted(set(map_names.values()), key=str.lower), "pages": len(map_queues)})


@app.get("/mapeditor", response_class=HTMLResponse)
async def map_editor(request: Request, t: str = ""):
    user = read_token(t)
    page = {"name": user["name"] if user else "", "token": t if user else ""}
    return templates.TemplateResponse(request, "mapeditor.html", {"page": page}, headers={"Cache-Control": "no-store"})


@app.websocket("/mapeditor/ws")
async def map_editor_socket(page: WebSocket) -> None:
    """First message: {"token"}, empty to only watch. Then {"layer", "action", "item", "req"} per edit."""
    await page.accept()

    async def send_waiting(queue: asyncio.Queue) -> None:
        while (message := await queue.get()) is not None:
            await page.send_json(message)
        await page.close()

    sender = None
    try:
        hello = await page.receive_json()
        user = read_token(hello.get("token")) if isinstance(hello, dict) and isinstance(hello.get("token"), str) else None
        queue = asyncio.Queue(MAX_WAITING_MESSAGES)
        # no await between the full lists and being registered: no edit can be missed
        queue.put_nowait({"type": "all", "layers": {name: list(layer.items.values()) for name, layer in map_layers.items()},
                          "name": user["name"] if user else ""})
        map_queues[page] = queue
        if user:
            map_names[page] = user["name"]
        send_map_users()
        sender = asyncio.create_task(send_waiting(queue))
        while True:
            message = await page.receive_json()
            if not isinstance(message, dict):
                continue
            layer = map_layers.get(message.get("layer")) if isinstance(message.get("layer"), str) else None
            try:
                result = layer.change(message.get("action"), message.get("item"), user["name"]) if user and layer else None
            except OSError:
                logger.exception("Could not save the shared map")
                result = None
            if result is None:
                send_to_maps({"type": "refused", "req": message.get("req")}, page)
                continue
            result["layer"] = message["layer"]
            for other in list(map_queues):
                send_to_maps({**result, "req": message.get("req")} if other is page else result, other)
    except (WebSocketDisconnect, RuntimeError, ValueError, KeyError):
        pass  # page closed (RuntimeError: closed by send_waiting) or not JSON
    finally:
        map_queues.pop(page, None)
        map_names.pop(page, None)
        if sender:
            sender.cancel()
        send_map_users()


### SHARED MAP: VALLEY WIND FOR THE GAME
@app.get("/valleywind.json")
def valleywind_json():
    """All arrows as they are saved."""
    return {"arrows": list(map_layers["wind"].items.values())}


def valleywind_line(a: dict) -> list[list[float]]:
    """Arrow as a line (side, tip, side, tip, tail), as in talwind.geojson."""
    def point(km: float, direction: float, start: list[float]) -> list[float]:
        return [start[0] + km * sin(radians(direction)) / (111.32 * cos(radians(a["lat"]))),
                start[1] + km * cos(radians(direction)) / 110.57]
    middle = [a["lon"], a["lat"]]
    tip, tail = point(a["km"] / 2, a["dir"], middle), point(-a["km"] / 2, a["dir"], middle)
    sides = [point(a["km"] * 0.45, a["dir"] + 180 + turn, tip) for turn in (-28, 28)]
    return [[round(lon, 6), round(lat, 6)] for lon, lat in (sides[0], tip, sides[1], tip, tail)]


@app.get("/valleywind.geojson")
def valleywind_geojson():
    """All arrows for the tile scripts and QGIS."""
    return {"type": "FeatureCollection", "name": "talwind", "features": [
        {"type": "Feature", "properties": {"id": a["id"], "dir": a["dir"], "km": a["km"]},
         "geometry": {"type": "LineString", "coordinates": valleywind_line(a)}} for a in map_layers["wind"].items.values()]}


# Map tiles of the game, same as in the tile scripts: top left corner of tile X31_Y16 and the size, in degrees
TILE_LAT, TILE_LON, TILE_H, TILE_W = 47.48802456352513, 13.233287974359211, 0.1096, 0.16


@app.get("/valleywind/tiles.json")
def valleywind_tiles():
    """Content of the game's files data/json/talwind/talwind_X.._Y...json, for the update in the game.
    Coordinates go from 0 to 1 over the tile, right and down. Each arrow is in the tile of its tip."""
    tiles: dict[str, dict] = {}
    for a in map_layers["wind"].items.values():
        line = valleywind_line(a)
        right, down = floor((line[1][0] - TILE_LON) / TILE_W), floor((TILE_LAT - line[1][1]) / TILE_H)
        lon, lat = TILE_LON + right * TILE_W, TILE_LAT - down * TILE_H
        tile = tiles.setdefault(f"X{right + 31}_Y{16 - down}", {"type": "FeatureCollection", "features": []})
        tile["features"].append({"type": "Feature", "properties": {"id": a["id"]}, "geometry": {
            "type": "LineString", "coordinates": [[round((x - lon) / TILE_W, 6), round((lat - y) / TILE_H, 6)] for x, y in line]}})
    return {"tiles": tiles}


### SHARED MAP: TAKEOFFS, LANDINGS AND AIRFIELDS FOR THE GAME
@app.get("/places.json")
def places_json():
    """All of them as they are saved."""
    return {name + "s": list(map_layers[name].items.values()) for name in ("takeoff", "landing", "airfield")}


### SHARED MAP: TURBULENCE AND CONVERGENCE FOR THE GAME
@app.get("/areas.json")
def areas_json():
    """All of them as they are saved."""
    return {name: list(map_layers[name].items.values()) for name in ("turbulence", "convergence")}


### SHARED MAP: AIRSPACES FOR THE GAME
def airspace_ring(a: dict) -> list[list[float]]:
    return [[lon, lat] for lat, lon in a["points"] + a["points"][:1]]


@app.get("/airspaces.json")
def airspaces_json():
    """All airspaces as they are saved."""
    return {"airspaces": list(map_layers["airspace"].items.values())}


@app.get("/airspace.js")
def airspace_js():
    """Same content as static/airspace.js (the original data) with the edited airspaces, for the map pages:
    all airspaces, the borders of the high ones and the areas of the control zones, then the functions of that file."""
    airspaces = list(map_layers["airspace"].items.values())
    zones = [a for a in airspaces if a["low"] == 0 and "CTR" in a["name"]]

    def features(items: list[dict], kind: str, coordinates) -> str:
        return json.dumps({"type": "FeatureCollection", "features": [
            {"type": "Feature", "properties": {"Name": a["name"], "id": a["id"], "low": a["low"], "up": a["up"],
             # checkAirSpace puts it into the HTML of the page
             "comment": html.escape(a.get("comment", "")).replace("\n", "<br>")},
             "geometry": {"type": kind, "coordinates": coordinates(airspace_ring(a))}} for a in items]})

    with open("static/airspace.js", "r", encoding="utf-8") as f:
        original = f.read()
    text = "\n".join([
        f"var airspace = {features(airspaces, 'MultiPolygon', lambda ring: [[ring]])};",
        f"var airspaceLines = {features([a for a in airspaces if a not in zones], 'LineString', lambda ring: ring)};",
        f"var airspaceCTR = {features(zones, 'Polygon', lambda ring: [ring])};",
        original[original.index("function test("):]])
    return Response(text, media_type="text/javascript", headers={"Cache-Control": "no-cache"})


def color_code(value) -> str:
    """Custom colors of a player: 4 digits, one color (0-9) each, e.g. "0532".

    Always a string, a number would lose the leading zeros; if the game sends one anyway they
    are put back. "9999" (all white, the default) if there is no valid code, e.g. from older games.
    """
    if isinstance(value, (int, float)) and not isinstance(value, bool) and 0 <= value <= 9999 and value == int(value):
        value = f"{int(value):04d}"
    if isinstance(value, str) and re.fullmatch("[0-9]{4}", value):
        return value
    return "9999"


@websocket_handler("GAMESERVER_CLIENT_UPDATE_STATE", HandlerType.SERVER)
async def info_update_handler(message: WebSocketMessage) -> None:
    """
    Handle position updates from clients.

    This handler processes incoming WebSocket messages containing
    geographical data from clients. It updates the client's position
    information in the server's client registry.

    Example message format:
    {
        "event_name": "GAMESERVER_CLIENT_UPDATE",
        "to": "others",
        "payload": {
            "lat: 48.210033,
            "long": 16.363449,
            "alt": 2345,
            "rot_x": 0.3,
            "rot_y": 0.4,
            "rot_z": 0.5,
            "type": 1,
            "anim": 2,
            "cc": "0532"
        }
    }

    Parameters:
    - message (WebSocketMessage): The incoming WebSocket message containing
      the client's position data.
    """
    try:
        data = message.payload
        print("info_update_handler payload:", message.payload)
        Name = data.get("name")
        latitude = data.get("lat")
        longitude = data.get("long")
        altitude = data.get("alt")
        rotation_x = data.get("rot_x")
        rotation_y = data.get("rot_y")
        rotation_z = data.get("rot_z")
        aircraft_type = data.get("type")
        animation_state = data.get("anim")
        Tex = data.get("tex")
        Tp = data.get("tp")
        Flag = data.get("flag")
        custom_color = color_code(data.get("cc"))
        '''
        if not all(
            isinstance(x, int | float | any)
            for x in [name, latitude, longitude, altitude, rotation_x, rotation_y, rotation_z, aircraft_type, animation_state]
        ):
            for x in [
                name,
                latitude,
                longitude,
                altitude,
                rotation_x,
                rotation_y,
                rotation_z,
                aircraft_type,
                animation_state,
            ]:
                print(x, type(x))

            logger.error("Invalid data types in payload")
            return
        '''
        # Retrieve the current name or use a default if not set
        state = get_client_state(message.from_id)
        current_name = state.get("name", "Unknown") if state else "Unknown"

        # Update client state
        update_client_state(
            message.from_id,
            name=Name,
            lat=latitude,
            long=longitude,
            alt=altitude,
            rot_x=rotation_x,
            rot_y=rotation_y,
            rot_z=rotation_z,
            type=aircraft_type,
            anim=animation_state,
            tp = Tp,
            flag = Flag,
            tex=Tex,
            cc=custom_color,
        )
        logger.debug("Updated client info", client_id=message.from_id, data=data)
    except Exception as e:
        logger.exception("Error handling GAMESERVER_CLIENT_UPDATE", error=str(e))


@BackgroundTasks.periodic(interval=1, name="GAMESERVER_broadcast_nearby_clients")
async def broadcast_updates() -> None:
    """
    Periodically broadcast updates about nearby clients to each connected client.

    This function runs every second and performs the following steps for each client:
    1. Gets the client's current position
    2. Finds all other clients within the specified range
    3. Sends a GAMESERVER_NEARBY_UPDATE message containing information about nearby clients

    The message format sent to each client is:
    {
        "event_name": "GAMESERVER_NEARBY_UPDATE",
        "payload": {
            "nearby_clients": [
                {
                    "client_id": "uuid",
                    "name": "Client Name",
                    "lat": float,
                    "long": float,
                    "alt": float,
                    "rot_x": float,
                    "rot_y": float,
                    "rot_z": float,
                    "type": int,
                    "anim": int,
                    "cc": "4 digits"
                },
                ...
            ]
        }
    }
    """
    logger.debug("Starting broadcast cycle")

    # Iterate through all connected clients
    for client_id, client_data in clients.items():
        state = client_data["state"]

        # Get current client's position
        lat1, lon1 = state.get("lat", 0), state.get("long", 0)

        # Skip clients without valid position data
        if lat1 == 0 and lon1 == 0:
            continue

        nearby_clients = []

        # Check distance to all other clients
        for other_id, other_data in clients.items():
            # Skip self
            if client_id == other_id:
                continue

            other_state = other_data["state"]
            lat2, lon2 = other_state.get("lat", 0), other_state.get("long", 0)
            # Skip clients without valid position data
            if lat2 == 0 and lon2 == 0:
                continue

            # If client is within range, add their info to the nearby list
            if is_within_range(lat1, lon1, lat2, lon2):
                nearby_clients.append({
                    "client_id": other_id,
                    "name": other_state.get("name"),
                    "lat": lat2,
                    "long": lon2,
                    "alt": other_state.get("alt"),
                    "rot_x": other_state.get("rot_x"),
                    "rot_y": other_state.get("rot_y"),
                    "rot_z": other_state.get("rot_z"),
                    "type": other_state.get("type"),
                    "anim": other_state.get("anim"),
                    "tp" :  other_state.get("tp"),
                    "flag":  other_state.get("flag"),
                    "tex":  other_state.get("tex"),
                    "cc": other_state.get("cc", "9999"),
                })

        # also send if no nearby clients, to potentially clean old clients, could be improved:
        # TODO: check if last update was already empty for this client, if so, skip

        # if nearby_clients: # only send if there are nearby clients

        message = create_message(
            event_name="GAMESERVER_NEARBY_UPDATE", payload={"nearby_clients": nearby_clients}, to=client_id
        )
        await send_message(client_data["websocket"], message)



@websocket_handler("GAMESERVER_CLIENT_GPSTRACK", HandlerType.SERVER)
async def gpstrack_handler(message: WebSocketMessage) -> None:
    
    # sanitise each piece so the file stays inside tracks/ and get_task can still split on "_"
    parts = [safe_name_part(message.payload["taskname"]), safe_name_part(message.payload["name"]),
             safe_name_part(message.from_id[:5]), safe_name_part(message.payload["rtime"])]
    if not all(parts):
        logger.error("Invalid GPS track file name", parts=parts)
        return
    filename = "_".join(parts)
    print(filename)

    with open(os.path.join(tracks_path, filename + '.json'), 'w', encoding='utf-8') as f:
        json.dump(message.payload,f)

    #print(message.payload)
    

@websocket_handler("GAMESERVER_CLIENT_SETNAME", HandlerType.SERVER)
async def set_name_handler(message: WebSocketMessage) -> None:
    """
    Handle the GAMESERVER_CLIENT_SETNAME event from clients.

    This handler allows clients to update their display name on the server.
    It processes incoming WebSocket messages containing the new name and
    updates the client's information in the server's client registry.

    Example message format:
    {
        "event_name": "GAMESERVER_CLIENT_SETNAME",
        "to": "others",
        "payload": {
            "name": "Timmey"
        }
    }

    Parameters:
    - message (WebSocketMessage): The incoming WebSocket message containing
      the client's new name.
    """

    try:
        print("set_name_handler payload:", message.payload)
        name = message.payload.get("name", "")
        tex = message.payload.get("tex", "")
        if not isinstance(name, str) or not name.strip():
            logger.error("Invalid name format")
            return

        # Get existing state to preserve other fields
        existing_state = get_client_state(message.from_id) or {}

        # Create new state dict with updated name
        new_state = existing_state.copy()
        new_state["name"] = name.strip()
        new_state["tex"] = tex.strip()

        # Update state with all fields
        update_client_state(message.from_id, **new_state)
        logger.debug("Updated client name", client_id=message.from_id, name=name)



    except Exception as e:
        logger.exception("Error handling GAMESERVER_CLIENT_SETNAME", error=str(e))


'''
@websocket_handler("GAMESERVER_CLIENT_GETTASKLIST", HandlerType.SERVER)
async def set_tasklist_handler(message: WebSocketMessage) -> None:
    import os
    
    filepath = os.path.dirname(os.path.realpath(__file__))
    #parent = os.path.abspath(os.path.join(filepath, os.pardir))
    taskfiles = os.listdir(filepath + "/tasks")

    try:
        return WebSocketMessage(event_name="TASKLIST", payload={"tasks":taskfiles}, to=message.from_id)
    
    except Exception as e:
        logger.exception("Error handling GAMESERVER_CLIENT_SETNAME", error=str(e))
'''

### RANKING
UNFINISHED_RTIME = 9999999  # the game sends this as race time if the task was not finished
MAX_TASK_TRACKS = 20  # full tracks sent with a task (100-300 KB each); the ranking lists everyone


def rank_tracks(taskname: str) -> list[dict]:
    """Best finished run of each player for a task, fastest first. Uses only the file names
    (<task>_<player>_<client id>_<race time>.json, see gpstrack_handler), as tracks are big."""
    best: dict[str, dict] = {}
    for filename in sorted(os.listdir(tracks_path)):
        stem, ext = os.path.splitext(filename)
        parts = stem.split("_")
        if ext != ".json" or len(parts) < 4 or parts[0] not in (taskname, safe_name_part(taskname)):
            continue
        try:
            rtime = float(parts[-1])
        except ValueError:
            continue
        if not 0 < rtime < UNFINISHED_RTIME:
            continue
        name = "_".join(parts[1:-2])
        if name not in best or rtime < best[name]["rtime"]:
            best[name] = {"name": name, "rtime": rtime, "file": filename}
    return sorted(best.values(), key=lambda r: r["rtime"])


@lru_cache(maxsize=4096)
def _read_track_model(path: str, mtime: float) -> str:
    try:
        with open(path, "r", encoding="utf-8") as f:
            params = json.load(f).get("parameters")
    except (OSError, ValueError, AttributeError):
        logger.exception("Could not read the model of a track", path=path)
        return ""
    if isinstance(params, dict):
        params = params.get("Name")  # whole parameter set instead of just the name
    return params.strip()[:60] if isinstance(params, str) else ""


def track_model(filename: str) -> str:
    """Name of the aircraft model flown ("parameters" in the track), "" for tracks without it.
    Tracks are big and don't change, so each file is only read once."""
    path = os.path.join(tracks_path, filename)
    try:
        return _read_track_model(path, os.path.getmtime(path))
    except OSError:
        return ""


@websocket_handler("get_task", HandlerType.SERVER)
async def set_task_handler(message: WebSocketMessage) -> None:
    try:
        reload_tasks()
        mode = message.payload.get("mode", "")  # "live", "freefly" or "" (contest: task by name)
        thistask = {}
        found = False
        for t in taskdata["tasks"]:
            if message.payload.get("name", "") == t["name"]:
                thistask = t
                found = True
                break
        if mode == "freefly":
            thistask = with_freefly_weather(thistask if found else FREEFLY_FALLBACK)
            found = True
        elif mode == "live":
            thistask = pick_live_task() or {}
            found = bool(thistask)
        if found:
            if mode:
                # the page asks again when the next live race (and its weather) starts
                thistask["mode"] = mode
                thistask["seconds_left"] = live_race_seconds_left()
            # free fly is not a race: no ranking, no other tracks
            ranking = [] if mode == "freefly" else rank_tracks(thistask["name"])

            tracks = []
            # other players are live in the live race, so it does not need their old tracks
            for entry in [] if mode == "live" else ranking[:MAX_TASK_TRACKS]:
                try:
                    with open(os.path.join(tracks_path, entry["file"]), "r", encoding="utf-8") as f:
                        t = json.load(f)
                    entry["name"] = t["name"]
                except (OSError, ValueError, KeyError):
                    logger.exception("Skipping unreadable track", file=entry["file"])
                    continue
                thisu = getUser(t["name"]) or {}
                t["tex"] = thisu.get("tex", "1.png")
                t["flag"] = thisu.get("flag", "https://flagcdn.com/de.svg")
                tracks.append(t)

            thistask["tracks"] = tracks
            # file names hold the sanitised player name, so look the flags up by that
            flags = {safe_name_part(u.get("name")): u.get("flag", "") for u in load_userdb()["users"]} if ranking else {}
            thistask["ranking"] = [
                {
                    "name": r["name"],
                    "rtime": r["rtime"],
                    "flag": flags.get(safe_name_part(r["name"]), ""),
                    "model": track_model(r["file"]),
                }
                for r in ranking
            ]

            return WebSocketMessage(event_name="TASK", payload=thistask, to=message.from_id)
        else:
            print("couldent find task")
    except Exception as e:
        logger.exception("Error handling GAMESERVER_CLIENT_SETNAME", error=str(e))



if __name__ == "__main__":
    import uvicorn
    #global userdb

    #reload_tasks()


    # check if /storage/users.json exist, if not create with default


    if HOST == "0.0.0.0":
        print(f"Listening on all interfaces - open http://<this computer's IP>:{PORT}/cloudbase1337")
    uvicorn.run(app, host=HOST, port=PORT)
    print("post start")
