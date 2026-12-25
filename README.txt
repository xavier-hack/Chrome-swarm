CHROME SWARM - LilyGO T-Embed CC1101

FLASH IT (Arduino IDE)
1. Boards Manager: install "esp32 by Espressif Systems".
2. Open ChromeSwarm.ino (keep all files together in a folder named ChromeSwarm).
3. Tools: Board = ESP32S3 Dev Module, USB CDC On Boot = Enabled,
   Flash Size = 16MB, PSRAM = OPI PSRAM.
4. Upload. If no port appears: hold the knob button, tap reset, release, retry.

CONTROLS
Turn knob: steer      Click knob: Sandevistan
Tap side: stop / go   Hold side: pause (tap side again to quit the run)

IF SOMETHING LOOKS OFF (top of ChromeSwarm.ino)
Upside down: FLIP_SCREEN   Yellow looks cyan: SWAP_RED_BLUE   Steering reversed: REVERSE_KNOB
