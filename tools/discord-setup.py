"""Builds the Beatbench community's Discord server: channels, roles, welcome texts and icon.

    python tools/discord-setup.py

You need an empty server of your own and a bot (https://discord.com/developers/applications). The script asks
for the bot's token (typed hidden, kept only in memory, sent only to discord.com), opens the page that adds the
bot to your server, shows what it will do and asks before it changes anything.

Safe to run again: what is already there (by name) is kept, and texts are only posted in empty channels.
Afterwards the bot can be removed from the server: nothing needs it. Python's standard library only.
"""
import base64
import getpass
import json
import struct
import sys
import time
import urllib.error
import urllib.request
import webbrowser
import zlib

API = "https://discord.com/api/v10"
SITE = "https://github.com/MacszB/Beatbench"
TEXT, VOICE, CATEGORY = 0, 2, 4

# permission bits (Discord's documentation, "Permissions")
KICK, BAN, ADMIN = 1 << 1, 1 << 2, 1 << 3
SEND, MANAGE_MESSAGES, MENTION_EVERYONE = 1 << 11, 1 << 13, 1 << 17
MANAGE_THREADS, PUBLIC_THREADS, PRIVATE_THREADS, SEND_IN_THREADS = 1 << 34, 1 << 35, 1 << 36, 1 << 38
TIMEOUT = 1 << 40

ROLES = [  # name, colour, permissions, shown apart in the member list
    ("Admin", 0xFF7A85, ADMIN, True),
    ("Moderator", 0x5FD6BD, KICK | BAN | MANAGE_MESSAGES | MANAGE_THREADS | TIMEOUT, True),
    ("Tester", 0xF0C66E, 0, False),
]

LAYOUT = [  # section, read-only, [(channel, type, topic)]
    ("Info", True, [
        ("welcome", TEXT, "What Beatbench is and where to start"),
        ("rules", TEXT, "Short and simple"),
        ("announcements", TEXT, "New versions and news"),
    ]),
    ("Beatbench", False, [
        ("general", TEXT, "Anything about Beatbench"),
        ("help", TEXT, "Stuck? Ask here"),
        ("bug-reports", TEXT, "Something broken? The pinned message says what to include"),
        ("ideas", TEXT, "What should Beatbench do next?"),
    ]),
    ("Music", False, [
        ("share-your-beats", TEXT, "Post what you made"),
        ("feedback", TEXT, "Ask for honest opinions on a track, and give some back"),
    ]),
    ("Voice", False, [("Hangout", VOICE, None)]),
]
# what a new Discord server starts with: used instead of making a second one
SAME_AS = {("Hangout", VOICE): "General"}
STARTER_SECTIONS = ("Text Channels", "Voice Channels")

POSTS = {  # channel: (text, pinned)
    "welcome": (f"""# Welcome to Beatbench
Beatbench is a free, open source beat maker for Windows: a channel rack, piano roll, playlist, mixer and vocal studio.

**Download:** <{SITE}/releases/latest>
**User guide:** <{SITE}/blob/main/docs/USER_GUIDE.md>
**Source code:** <{SITE}>

**Where to go**
- {{help}}: questions about using it
- {{bug-reports}}: something is broken
- {{ideas}}: what you would like to see
- {{share-your-beats}}: show what you made

The installer isn't code-signed yet, so Windows may say "Windows protected your PC". Only download Beatbench from the GitHub link above.""", False),
    "rules": ("""# Rules
1. **Be kind.** No harassment, hate speech or personal attacks.
2. **No spam** or unasked-for advertising, in channels or in direct messages.
3. **Share only what you may share.** Your own music is welcome; pirated software, sample packs and songs are not.
4. **Keep it safe for everyone.** No sexual or shocking content.
5. **Criticise the track, not the person.**
6. **Don't share private information**, yours or anyone else's.

Moderators can remove messages and members that break these rules. Discord's own rules apply too: <https://discord.com/guidelines>""", False),
    "bug-reports": ("""**Reporting a bug?** Copy this and fill it in:
```
Beatbench version:
Windows version (10 or 11):
What I did:
What happened:
What I expected:
```
**Crunchy or stuttering sound?** Press **F12** while a song plays and add a screenshot of the window that opens. "Engine load" above 100% means the computer can't keep up. Also say which other programs were running.

Check that screenshots don't show anything private before you post them.""", True),
}


class DiscordError(Exception):
    pass


class Discord:
    def __init__(self, token, base=API):
        self.token, self.base = token, base

    def __call__(self, method, path, body=None):
        data = None if body is None else json.dumps(body).encode()
        for _ in range(8):
            req = urllib.request.Request(self.base + path, data=data, method=method, headers={
                "Authorization": "Bot " + self.token,
                "Content-Type": "application/json",
                "User-Agent": "DiscordBot (https://discord.com, 1.0)",
            })
            try:
                with urllib.request.urlopen(req, timeout=30) as r:
                    raw = r.read()
                    return json.loads(raw) if raw else None
            except urllib.error.HTTPError as e:
                raw = e.read().decode("utf-8", "replace")
                if e.code == 429:  # too fast: Discord says how long to wait
                    try:
                        wait = float(json.loads(raw).get("retry_after", 2))
                    except ValueError:
                        wait = 5
                    time.sleep(wait + .1)
                    continue
                if e.code == 401:
                    raise DiscordError("Discord didn't accept the token. On the bot's page: Bot, Reset Token, copy the new one.") from None
                raise DiscordError(f"{method} {path}: Discord answered {e.code}: {raw[:300]}") from None
            except urllib.error.URLError as e:
                raise DiscordError(f"Couldn't reach Discord: {e.reason}") from None
        raise DiscordError("Discord kept asking to slow down. Wait a few minutes and run this again.")


def icon_png(size=512):
    """The logo: the coral square with the mint one behind it, on the app's dark background."""
    side, radius, shift = size * .40, size * .10, size * .165
    x0 = y0 = (size - side - shift) / 2

    def cover(x, y, left, top):  # how much of a pixel the rounded square covers (soft edges)
        half = side / 2
        dx = max(abs(x - left - half) - half + radius, 0)
        dy = max(abs(y - top - half) - half + radius, 0)
        return min(max(radius - (dx * dx + dy * dy) ** .5 + .5, 0), 1)

    rows = bytearray()
    for y in range(size):
        rows.append(0)
        for x in range(size):
            c = (0x17, 0x1A, 0x20)
            for colour, off in (((0x5F, 0xD6, 0xBD), shift), ((0xFF, 0x7A, 0x85), 0)):
                a = cover(x + .5, y + .5, x0 + off, y0 + off)
                c = tuple(b + (f - b) * a for b, f in zip(c, colour))
            rows.extend(round(v) for v in c)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))


def build(api, guild_id, say=print):
    guild = api("GET", f"/guilds/{guild_id}")
    me = api("GET", "/users/@me")["id"]

    # the server: the icon if it has none, notifications for mentions only, a verified email to write
    change = {"default_message_notifications": 1, "explicit_content_filter": 2,
              "verification_level": max(1, guild.get("verification_level", 0))}
    if not guild.get("icon"):
        change["icon"] = "data:image/png;base64," + base64.b64encode(icon_png()).decode()
    api("PATCH", f"/guilds/{guild_id}", change)
    say("Server settings and icon: done")

    roles = {r["name"]: r for r in api("GET", f"/guilds/{guild_id}/roles")}
    everyone = next(r for r in roles.values() if r["id"] == guild_id)
    if int(everyone["permissions"]) & MENTION_EVERYONE:
        api("PATCH", f"/guilds/{guild_id}/roles/{guild_id}", {"permissions": str(int(everyone["permissions"]) & ~MENTION_EVERYONE)})
    for name, colour, permissions, apart in ROLES:
        if name not in roles:
            roles[name] = api("POST", f"/guilds/{guild_id}/roles", {"name": name, "color": colour, "permissions": str(permissions), "hoist": apart})
            say(f"Role {name}: made")

    channels = api("GET", f"/guilds/{guild_id}/channels")

    def find(name, kind):
        return next((c for c in channels if c["type"] == kind and c["name"] == name), None)

    talk = SEND | PUBLIC_THREADS | PRIVATE_THREADS | SEND_IN_THREADS
    read_only = [{"id": guild_id, "type": 0, "deny": str(talk), "allow": "0"},
                 {"id": roles["Moderator"]["id"], "type": 0, "allow": str(SEND), "deny": "0"},
                 {"id": me, "type": 1, "allow": str(SEND), "deny": "0"}]
    ids = {}
    for section, locked, wanted in LAYOUT:
        category = find(section, CATEGORY)
        if category is None:
            category = api("POST", f"/guilds/{guild_id}/channels", {"name": section, "type": CATEGORY, "permission_overwrites": read_only if locked else []})
            channels.append(category)
        for name, kind, topic in wanted:
            body = {"name": name, "parent_id": category["id"]}
            if topic:
                body["topic"] = topic
            there = find(name, kind)
            starter = None if there else find(SAME_AS.get((name, kind)), kind)
            if there and there.get("parent_id") == category["id"]:
                say(f"{section} / {name}: already there")
            elif there or starter:
                there = there or starter
                there.update(api("PATCH", f"/channels/{there['id']}", body))
                say(f"{section} / {name}: moved here")
            else:
                if locked:
                    body["permission_overwrites"] = read_only
                there = api("POST", f"/guilds/{guild_id}/channels", {**body, "type": kind})
                channels.append(there)
                say(f"{section} / {name}: made")
            ids[name] = there["id"]

    # the sections a new server starts with, once nothing is left in them
    for name in STARTER_SECTIONS:
        old = find(name, CATEGORY)
        if old and not any(c.get("parent_id") == old["id"] for c in channels):
            api("DELETE", f"/channels/{old['id']}")
            say(f"Empty starter section \"{name}\": removed")

    for name, (text, pinned) in POSTS.items():
        for other, cid in ids.items():
            text = text.replace("{" + other + "}", f"<#{cid}>")
        if api("GET", f"/channels/{ids[name]}/messages?limit=1"):
            say(f"Text in {name}: the channel has messages already, nothing posted")
            continue
        message = api("POST", f"/channels/{ids[name]}/messages", {"content": text, "allowed_mentions": {"parse": []}})
        if pinned:
            api("PUT", f"/channels/{ids[name]}/messages/pins/{message['id']}")
        say(f"Text in {name}: posted")


def choose_server(api):
    app = api("GET", "/applications/@me")
    guilds = api("GET", "/users/@me/guilds")
    if not guilds:
        link = f"https://discord.com/oauth2/authorize?client_id={app['id']}&scope=bot&permissions={ADMIN}"
        print("\nNow add the bot to your server. This page opens in your browser:\n  " + link)
        webbrowser.open(link)
        while not guilds:
            input("Choose your Beatbench server there, click Authorize, then press Enter here... ")
            guilds = api("GET", "/users/@me/guilds")
            if not guilds:
                print("The bot isn't in a server yet.")
    if len(guilds) == 1:
        return guilds[0]
    for i, g in enumerate(guilds, 1):
        print(f"  {i}. {g['name']}")
    while True:
        answer = input("Which server (number)? ").strip()
        if answer.isdigit() and 1 <= int(answer) <= len(guilds):
            return guilds[int(answer) - 1]


def main():
    print("Beatbench Discord setup\n")
    token = getpass.getpass("Paste the bot's token and press Enter (nothing shows while you paste): ").strip()
    if not token:
        print("No token, nothing done.")
        return 1
    api = Discord(token)
    try:
        guild = choose_server(api)
        print(f"\nServer: {guild['name']}\nThis will add:")
        for section, locked, wanted in LAYOUT:
            print(f"  {section}{' (read-only)' if locked else ''}: " + ", ".join(c[0] for c in wanted))
        print("  Roles: " + ", ".join(r[0] for r in ROLES))
        print("  The icon, if there is none; texts in " + ", ".join(POSTS))
        if input("Go ahead? (y/n) ").strip().lower() not in ("y", "yes"):
            print("Nothing changed.")
            return 1
        build(api, guild["id"])
    except DiscordError as e:
        print(f"\nStopped: {e}\nIt is safe to run this again.")
        return 1
    print("\nDone. You can remove the bot now: right-click it in the member list, Kick.")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (KeyboardInterrupt, EOFError):
        print("\nStopped.")
        sys.exit(1)
