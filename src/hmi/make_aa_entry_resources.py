"""Build the local NbtWiredAuto plugin package (XML, manifest, text/image zips). Never installs anything.
Usage: python make_aa_entry_resources.py <output-dir>   (libNbtWiredAuto.so is built separately in the QNX VM)
Text ids 2..9 are the status lines (50..56: the settings pages; checkbox texts are in the XML) the plugin switches between (aa_entry_plugin.cpp kTxt*)."""
from pathlib import Path
import shutil
import sys
import zipfile
import xml.etree.ElementTree as ET

source = Path(__file__).resolve().parent
output = Path(sys.argv[1]).resolve()
output.mkdir(parents=True, exist_ok=True)
for name in ('NbtWiredAuto.xml', 'NbtWiredAuto.manifest'):
    ET.parse(source / name)
    shutil.copyfile(source / name, output / name)
# keep every line short: the page shows about 25 characters per line (car 2026-11-08)
ENGLISH = {
    1: 'Android Auto',
    2: 'Connect via USB.',
    3: 'No phone connected.',
    4: 'Starting...',
    5: 'Device connected.',   # session running (back since 2026-12-04, user)
    6: 'Reconnect the phone.',
    7: 'Device is unsupported.',
    8: 'Service not running...',
    9: 'Connect only the phone.',
    10: 'Picture mode',
    11: 'Split screen',
    12: 'Full width',
    13: 'Tip: 16:9 + split screen',
    14: 'Widescreen: a bit softer',
    15: 'To switch: disconnect',
    16: 'Split screen (active)',
    17: 'Full width (active)',
    18: 'Picture mode saved',
    19: 'Restart service',
    20: 'Service restarting',
    21: 'Restart system',
    23: 'Restart now',
    24: 'Rebooting ...',
    25: 'Not yet: 30 s after boot',
    26: 'Restart already running',
    27: 'Open the page again',
    28: 'Diagnostic server not reachable',
    29: 'Reset refused by the unit',
    30: 'No answer from diagnostic server',
    31: 'Start at boot: on',
    32: 'Start at boot: off',
    33: 'Setting saved',
    34: 'Start at boot',
    38: 'Decoder: Software',
    39: 'Decoder: Hardware',
    40: 'Decoder',
    46: 'Please restart the system.',
    50: 'Settings',
    52: 'Reset settings',
    53: 'Reset all settings?',
    54: 'Yes',
    55: 'No',
    56: 'Reboot',
    62: 'Settings',
    63: 'Settings',
    67: 'Press OPTION for',
    68: 'Settings.',
    69: 'Settings.',
    79: 'Settings.',
    96: 'Color scheme: Automatic',
    97: 'Color scheme: Day',
    98: 'Color scheme: Night',
    108: 'Color scheme',
    # About (Settings, user 2026-12-06; 145..148 the user's words, 2026-12-07)
    144: 'About',
    145: 'NBT Android Auto, Android Auto for BMW NBT',
    146: '\u00a9 2026 Amogh Munikote and contributors.',
    147: 'https://github.com/amoghmunikote/nbt-android-auto',
    148: 'Free software under the GNU GPL v3.',
    150: 'Reboot and use slot A',
    151: 'Reboot and use slot B',
    152: 'Reboot head unit and use slot A?',
    153: 'Reboot head unit and use slot B?',
}
# "Audio gain" (user 2026-12-08): the gauge's text by its value, -24 .. +24 dB in 3 dB steps
# (aa_entry_plugin.cpp kGain: GAIN_FIRST + step; 175 .. 191, 183 = 0 dB)
GAIN_FIRST = 175
for i in range(17):
    db = -24 + 3 * i
    ENGLISH[GAIN_FIRST + i] = 'Audio gain: %s dB' % ('0' if db == 0 else '%+d' % db)
# The status lines once more for the full-screen page (state 13, iDrive's TerminalUI type; user 2026-12-04): there an
# element of iDrive's covers the line's start, so these copies start with HOLD_PAD spaces. Ids HOLD_FIRST.. in the
# order of HOLD_STATUS; the plugin maps them the same way (aa_entry_plugin.cpp, kHoldPadFirst).
HOLD_PAD = 30   # 20 until 2026-12-04 (car: "Device connected" lost its "Devi")
HOLD_FIRST = 70
HOLD_STATUS = (2, 3, 4, 5, 6, 7, 8, 9, 46)
for i, base in enumerate(HOLD_STATUS):
    ENGLISH[HOLD_FIRST + i] = ' ' * HOLD_PAD + ENGLISH[base].strip() if ENGLISH[base].strip() else ENGLISH[base]
# the two lines under the status, where the settings are (user 2026-12-04): "Press OPTION for" (67), then
# "Settings." (79; 68 / 69 kept as aliases); padded alike
for i in (67, 68, 69, 79):
    ENGLISH[i] = ' ' * HOLD_PAD + ENGLISH[i]
# every iDrive language gets the English texts
languages = ['de', 'en-UK', 'en-US', 'es-US', 'es-ES', 'fr-FR', 'fr-CA', 'it', 'pt', 'ru']
with zipfile.ZipFile(output / 'NbtWiredAuto_ALL_Texts.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    for language in languages:
        body = '100000=' + language + '\n' + ''.join('%d=%s\n' % (k, v) for k, v in sorted(ENGLISH.items()))
        archive.writestr(language + '.txt', body)
with zipfile.ZipFile(output / 'NbtWiredAuto_ALL_Images.zip', 'w'):
    pass
print('Local package resources created:', output)
