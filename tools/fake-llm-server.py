"""A stand-in for a local model server (OpenAI-compatible, like Ollama) for Beatbench's assistant
self-test. It answers on 127.0.0.1 only and streams canned replies: a trap beat with actions, or a
tour to the mixer. Nothing goes anywhere else.

    python tools/fake-llm-server.py 8765
"""
import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TRAP = (
    "Here is a dark trap beat at 140 BPM with rolling hats.\n"
    "```actions\n"
    + json.dumps([
        {"do": "newPattern", "name": "Dark trap", "length": 16},
        {"do": "steps", "channel": "Kicks: Punchy", "steps": "x-----x---x-----"},
        {"do": "steps", "channel": "clap", "steps": "----x-------x---"},
        {"do": "steps", "channel": "hat", "steps": "x-x-x-xxx-x-x-x3"},
        {"do": "tempo", "bpm": 140},
        {"do": "open", "window": "rack"},
    ])
    + "\n```"
)
MIXER = (
    "The mixer is the sliders button in the toolbar (or press F9).\n"
    "```actions\n"
    + json.dumps([{"do": "guide", "steps": [{"target": "btn-mix", "text": "Open the mixer here."}, {"target": "mix-strips", "text": "Each channel has a strip."}]}])
    + "\n```"
)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path.endswith("/models"):
            body = json.dumps({"data": [{"id": "fake-model"}]}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_error(404)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        req = json.loads(self.rfile.read(n) or b"{}")
        last = req.get("messages", [{}])[-1].get("content", "")
        text = TRAP if "trap beat" in last.split("USER MESSAGE:")[-1] else MIXER
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Connection", "close")
        self.end_headers()
        # in small pieces, as a model streams
        for i in range(0, len(text), 24):
            chunk = {"choices": [{"delta": {"content": text[i:i + 24]}, "finish_reason": None}]}
            self.wfile.write(("data: " + json.dumps(chunk) + "\n\n").encode())
            self.wfile.flush()
        self.wfile.write(("data: " + json.dumps({"choices": [{"delta": {}, "finish_reason": "stop"}]}) + "\n\ndata: [DONE]\n\n").encode())


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
