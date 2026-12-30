"""Validate the original 8PM QR Controller profile without the proprietary app."""
from html.parser import HTMLParser
from pathlib import Path
from collections import Counter

class Layout(HTMLParser):
    def __init__(self):
        super().__init__()
        self.commands = []
        self.joysticks = []
        self.ids = []
        self.dpad = 0
        self.scripts = []
        self.styles = []
        self.mapping = None
    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        classes = a.get("class", "").split()
        if "id" in a:
            self.ids.append(a["id"])
        if a.get("id") == "controller-container":
            self.mapping = a.get("data-button-mapping")
        if "control-button" in classes:
            self.commands.append(a["data-command"])
            assert a.get("data-user-label")
        if "joystick-container" in classes:
            self.joysticks.append(a["data-joystick"])
        if "control-dpad" in classes:
            self.dpad += 1
        if set(classes) & {"control-button", "joystick-container", "control-dpad"}:
            x,y = map(float, a["data-pos"].split(","))
            assert -1 <= x <= 1 and -1 <= y <= 1
            assert all(0 < float(v) <= 1 for v in a["data-size"].split(","))
        if tag == "script" and "src" in a:
            self.scripts.append(a["src"])
        if tag == "link" and a.get("rel") == "stylesheet":
            self.styles.append(a["href"])

path = Path(__file__).resolve().parents[1] / "controllers" / "80070001-Custom_Controller-8PM Mario Party 7.html"
p = Layout()
p.feed(path.read_text(encoding="utf-8"))
assert Counter(p.commands) == Counter(("A","B","X","Y","L2","R2","R1","Start","Select"))
assert Counter(p.joysticks) == Counter(("left","right"))
assert p.dpad == 1 and p.mapping == "ps4"
assert set(p.ids) >= {"controller-container","left-section","center-section","right-section","left-joystick","right-joystick"}
assert len(p.ids) == len(set(p.ids))
assert p.scripts == ["/controller/FlexController.js"]
assert set(p.styles) == {"/controller/common-controller.css","/controller/FlexController.css"}
print("PASS: QR layout commands, both sticks, D-pad, PS4 mapping, and FlexController contract")
