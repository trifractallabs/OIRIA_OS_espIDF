# Suggested apps

Stock apps from the Flipper Zero, the Apple Watch, and a Samsung Galaxy Watch. One row is one job. If both watches do it, the row says so.

Sorted by app name. Importance is for this watch.

- high: the sensor, the buzzer, the card, or the firmware can do it now.
- mid: worth a screen, but a radio, a pin, or the phone link is only partly there.
- low: needs a part this board does not have.

A few of these names are already a firmware app. That is not the whole job in the row.

| Name in this list | What is in the firmware |
|---|---|
| Archive, Gallery | Files. A horizontal browser. It can show a picture or text. |
| Heart rate, Blood oxygen, Steps, Exercise, Workout, Activity | Health, and the fitness session under it. No move, exercise, and stand rings. |
| Clock, Watch face | Face, and Watch. |
| Settings, About | Settings. It edits `v_env`. The version is one row. |
| Power | Settings shows the battery percent. There is still no fuel gauge. |
| Snake | Snake. Pong and 2048 are there too. |
| Bad USB | Ducky. A saved script, not a full payload manager. |
| Phone | A link screen. Bluetooth or the USB terminal. Not a call. |

appname|descriptor|importance
125 kHz RFID|Flipper. Read and save a low-frequency card.|low
About|Flipper, Apple, and Samsung. Firmware name and version.|high
Activity|Apple. Move, exercise, and stand for the day.|high
Alarm|Apple and Samsung. A time that fires and can wake the watch.|high
App store|Apple and Samsung. Install a package from the phone.|mid
Archive|Flipper. Browse saved files on the card.|high
Audiobooks|Apple. Play a spoken book.|low
Backtrack|Apple. Retrace a walk. Needs GPS.|low
Bad USB|Flipper. Replay a saved keystroke script as a USB keyboard.|mid
Barcode|Flipper catalog. Show a code on the screen.|mid
Bixby|Samsung. A voice command. Needs a microphone.|low
Blackjack|Flipper catalog. A card game.|low
Blood oxygen|Apple and Samsung. SpO2 from the optical sensor.|high
Blood pressure|Samsung. An estimate from the pulse. Those models have a different sensor.|low
Body composition|Samsung. Bioimpedance. Needs that analog front end.|low
Calculator|Apple and Samsung. Add, subtract, multiply, divide.|mid
Calendar|Apple and Samsung. What is on today.|mid
Camera remote|Apple and Samsung. Fire the phone shutter over the link.|mid
Clock|Flipper, Apple, and Samsung. The time on the idle screen.|high
Compass|Apple and Samsung. Heading. Needs a magnetometer.|low
Contacts|Apple and Samsung. A name, to start a message.|mid
Cycle tracking|Apple and Samsung. Log a period.|low
DAP Link|Flipper GPIO app. A USB debug probe. Needs a target board.|low
Depth|Apple Ultra. Water depth. Needs a pressure sensor rated for it.|low
Dice|Flipper. Roll a number.|low
Dolphin|Flipper. The pet on the idle screen.|low
ECG|Apple and Samsung. One lead from skin contacts. This board has none.|low
Email|Apple and Samsung. Read a mail.|mid
Energy score|Samsung. One number from sleep and the day.|mid
Exercise|Samsung. A timed walk, run, or ride with heart rate. See Workout.|high
Fall detection|Apple and Samsung. A hard accel pattern, then an alert.|mid
Find devices|Apple. Ping a paired object.|low
Find my phone|Samsung. Make the phone ring.|mid
Find people|Apple. Where a shared contact is.|low
Flashlight|Apple and Samsung. The screen held white.|high
Frequency analyzer|Flipper. Which Sub-GHz band is busy. No receiver on this board.|low
Gallery|Samsung. Pictures stored on the watch.|mid
Game of life|Flipper catalog. The cellular automaton.|low
GPIO|Flipper. Set a pin and read it back.|mid
Heart rate|Apple and Samsung. BPM from the optical sensor.|high
Home|Apple. A light or a lock in the house.|low
I2C scanner|Flipper GPIO app. List addresses on the bus.|mid
iButton|Flipper. Read a 1-Wire key. No reader here.|low
Infrared|Flipper. Learn and send a remote. No IR LED here.|low
Irregular rhythm|Apple and Samsung. Flag a bad pulse during a long wear.|mid
Maps|Apple and Samsung. A turn on the wrist. Needs a position fix.|low
Media controller|Samsung. Play, pause, and skip on the phone.|mid
Medications|Apple. A dose at a time.|mid
Messages|Apple and Samsung. Read a text and send a short reply.|mid
Mindfulness|Apple. A timed minute of breathing.|mid
Morse|Flipper catalog. Tap a message on the buzzer.|mid
Mouse jiggler|Flipper catalog. Nudge a USB mouse so a computer stays awake.|low
Music|Apple, Samsung, and Flipper. Play a file off the card, or control the phone.|mid
News|Apple. Headlines.|low
NFC|Flipper. Read and save a 13.56 MHz card. No reader here.|low
Noise|Apple. How loud the room is. Needs a microphone.|low
Notifications|Apple and Samsung. The list of what arrived.|high
Now playing|Apple. The track the phone is on.|mid
Passport|Flipper. A name and a count of saved signals.|low
Phone|Apple and Samsung. A call on the wrist. Needs a speaker and a radio for audio.|low
Photos|Apple. A picture pushed from the phone.|mid
Picopass|Flipper. Read that card family. No 13.56 MHz radio.|low
POCSAG|Flipper catalog. Read a pager burst. No receiver here.|low
Podcasts|Apple. An episode.|low
Power|Flipper. Battery and charge. This board has no fuel gauge yet.|mid
Reminders|Apple and Samsung. A note that fires.|high
Remote|Apple, for the TV box. Flipper, a saved Sub-GHz button. Neither radio is on this board.|low
Settings|Apple and Samsung. Display, radios, and about.|high
Shortcuts|Apple. Run a saved action.|low
Siren|Apple Ultra. A loud tone. This board has a buzzer, not a siren.|mid
Sleep|Apple and Samsung. Time asleep, from the accelerometer.|high
SmartThings|Samsung. A switch in the house.|low
Snake|Flipper. The bundled game.|low
Solitaire|Flipper catalog. A card layout.|low
SOS|Apple and Samsung. Hold a button and alert a contact.|mid
Steps|Samsung, and Apple's Activity. Count from the accelerometer.|high
Stocks|Apple. A price.|low
Stopwatch|Apple and Samsung. Start, stop, and lap.|high
Stress|Samsung. A number from the pulse over a minute.|mid
Sub-GHz|Flipper. Read and replay a saved signal under 1 GHz. The LoRa pins on this board are the panel.|low
Tetris|Flipper catalog. The falling blocks.|low
Timer|Apple and Samsung. Count down and beep.|high
TOTP|Flipper catalog. A one-time code from a saved secret.|mid
Training load|Apple. How hard the week of workouts was.|low
Translate|Apple. A phrase, spoken or typed.|low
U2F|Flipper. Answer a security-key prompt over USB.|mid
USB-UART|Flipper. Bridge USB to a serial pin.|mid
Vitals|Apple. Overnight heart rate, breathing, and wrist temperature.|mid
Voice memo|Apple and Samsung. Record a clip. Needs a microphone.|low
Walkie-talkie|Apple. Push to talk to another watch.|low
Wallet|Apple and Samsung. A card or a pass. Needs a secure element or NFC.|low
Watch face|Apple and Samsung. What the idle screen draws.|high
Water lock|Samsung. Ignore the touch until the buttons unlock it.|high
Weather|Apple and Samsung. Temperature and the day, fetched over the link.|mid
Workout|Apple. A timed session that keeps heart rate. See Exercise.|high
World clock|Apple and Samsung. The time in another city.|mid
