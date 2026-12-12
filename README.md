![RotorControl - ESP32 based remote rotator controller](assets/title.png)

# RotorControl
**RotorControl** is an ESP32 based project, designed to remotely control **Yaesu G-800/1000/2800** rotators from any device using a browser. The control unit of the aformentioned Yaesu rotators has an external control plug at the back. This Mini-DIN plug allows other devices to read out the rotor position and to start and stop rotations. In this project we use an ESP32 to connect to the control unit via this plug and to steer the rotator. It also connects to a local WiFi network and hosts a [Vue.js](https://vuejs.org/) based web interface, which can be accessed by any modern browser.

### Features:
- Remotely control rotator from a modern browser.  
- Support for multiple users to control the same rotor.
  - Users can temporarily lock the rotor for others.  
- Modern, easy-to-use user interface with:
  - Language support in English and German.
  - Multiple color themes for personalization.  
  - Customizable heading dial.  
- Intuitive "point-and-shoot" mode: simply tap on the dial to rotate to the desired position.  
- Save up to 10 favorite positions with customizable names for quick access.  
- Use the arrow keys on your keyboard for precise manual control of the rotor.  
- Smooth acceleration and deceleration.
- Use overlap area to optimize rotation path.
- Support for a mini display (SSD1306).

### User Interface
![Screenshot of the RotorContrl user interface](assets/controller-rot.png)

## Table of Contents
* [Hardware](#hardware)
  + [Pin Configuration](#pin-configuration)
* [Build & Flash Firmware](#build-flash-firmware)
  + [Step 1 (UI)](#step-1-ui)
  + [Step 2 (Firmware)](#step-2-firmware)
  + [Step 3 (Filesystem)](#step-3-filesystem)
* [Serial Monitor](#serial-monitor)
* [Initial Setup](#initial-setup)
  + [Connect to WiFi Network](#connect-to-wifi-network)
  + [Open UI](#open-ui)
* [Calibration](#calibration)
  + [Voltage Divider](#voltage-divider)
* [Users & Roles](#users--roles)
* [Reverse Proxy](#reverse-proxy)
* [MQTT](#mqtt)
* [Hamlib rotctld](#hamlib-rotctld)
* [Security](#security)


## Hardware
To build your own RotorControl device, you need the following components:

- **ESP32** development board with 4MB flash memory (WROOM 32, NodeMCU, DevKitC V4). [[↗]](https://www.az-delivery.de/en/products/esp-32-dev-kit-c-v4)
- **ADS1115** 16 bit ADC module. [[↗]](https://www.az-delivery.de/en/products/analog-digitalwandler-ads1115-mit-i2c-interface?_pos=1&_sid=02f9dc370&_ss=r)
- 2/3 voltage divider to scale down 0-4.5 V to 0-3 V, e.g.\
  $V_{\mathrm{in}} \leftrightarrow 1\mathrm{k}\Omega \leftrightarrow V_{\mathrm{out}} \leftrightarrow 2\mathrm{k}\Omega \leftrightarrow \mathrm{GND} $
- One **LED** with a corresponding resistor.
- One **push button**.
- **6-pin MINI-Din** cable and a corresponding plug or socket. [[↗]](https://www.reichelt.com/de/en/shop/product/build-in_mini-din_jack_6-pin-235714?country=de&CCTYPE=private&LANGUAGE=en#closemodal)
- SSD1306 OLED display **(optional)**, 0.96" with 128x64 pixels. [[↗]](https://www.az-delivery.de/en/products/0-96zolldisplay?_pos=1&_sid=6660f1687&_ss=r)

The links are only suggestions; various suppliers offer these parts.

### Pin Configuration
The project uses the following pin configuration. The pins can be changed in the UI under **Settings > System > I/O Pins** (applied after a reboot). The defaults are defined in `include/globals.h`.
| Hardware Pin | ESP Pin | Description / Function |
| ------------ | ------- | ----------- |
| LED $+$ | ESP Pin 19 | Status LED |
| Push Button | ESP Pin 32 & GND |Used to reset WiFi & toggle display. |
| ADS1115 SCL | ESP Pin 22 | ADC I²C Serial Clock |
| ADS1115 SDA | ESP Pin 21 | ADC I²C Serial Data |
| ADS1115 A0/C0  | Voltage divider $V_\mathrm{out}$ | ADC input, must not exceed 3.3 V |
| SSD1306 SCL | ESP Pin 22 | Display I²C Serial Clock |
| SSD1306 SDA | ESP Pin 21 | Display I²C Serial Data |
| Ext. control Mini-DIN Pin 1 | ESP Pin 25  | Rotate CW  |
| Ext. control Mini-DIN Pin 2 | ESP Pin 33  | Rotate CCW |
| Ext. control Mini-DIN Pin 3 | ESP Pin 26 (DAC) | Speed control:<br>Control unit accepts 0 to 5V.<br>ESP DAC delivers 0 to 3.3 V. |
| Ext. control Mini-DIN Pin 4 | Voltage divider $V_\mathrm{in}$ | Positional voltage:<br> Control unit outputs 0 to 4.5 V. |
| Ext. control Mini-DIN Pin 5 | GND  | Ground |
| Ext. control Mini-DIN Pin 6 | N/C  | - |

> [!CAUTION]
> Directly connecting Mini-DIN Pin 4 from the control unit's external control socket to any GPIO pin on the ESP32 or to an ADS1115 channel without a voltage divider will cause damage to these components!

> [!NOTE]
> The control unit requires a control voltage from 0-5 V to adjust the rotor's speed. In this setup, we use the integrated DAC of the ESP32 to generate the control-voltage. However, since the DAC is limited to 3.3V, the maximum achievable speed with RotorControl is limited to approximately 60% of full speed.



## Build & Flash Firmware
### Step 1 (UI)
Before compiling the firmware, you must first build the Vue.js web UI. Detailed instructions for this process can be found in the [vue-app/README](./vue-app/README.md). Follow the steps there to prepare the UI for deployment.

### Step 2 (Firmware)
RotorControl is developed using the [PlatformIO](https://platformio.org/) IDE on VSCode.\
Use the **Upload** task in PlatformIO to build and upload the firmware to the ESP.

>[!TIP]
> Adding `-D DEMO_MODE=1` to the `build_flags` section in `platformio.ini` compiles the firmware in a mode, where the commands for remotely disconnecting the ESP32 from WiFi and for performing OTA firmware updates are disabled.

### Step 3 (Filesystem)
RotorControl uses a LittleFS filesystem to store favorites and the setup page.\
Use the **Upload Filesystem Image** task in PlatformIO to build and upload the filesystem.



## Serial Monitor
RotorControl offers an extensive log output over a serial connection. Connect to the ESP with a baud rate of 115200 to monitor the device.


## Initial Setup
Upon first launch, RotorControl will boot into **setup mode**. In this mode, the ESP creates its own WiFi network called `RotorControl-XXXXXXXXXXXX`. When RotorControl is in **setup mode**, the LED lights up continously.

To set up RotorControl, connect your phone or laptop to that network and open a browser. Navigate to either `rotor.local` or `192.168.4.1`. In the interface that appears, you can first:
- set the admin user and password that is required to connect to the RotorControl UI. Leave the password empty to keep the current one. "Zurücksetzen" resets the port and all users to the default admin (`rotor` / `password`).
- optionally, change the port, under which RotorControl can be reached.

> [!TIP]
> Having an SSD1306 display connected can simplify the setup process by providing easy access to information, such as the device's status and IP address.

### Connect to WiFi Network
In **setup mode**, the ESP continously scans for available WiFi networks in the area. From the displayed list, select the network you want your ESP to connect to, enter the network password, and click on "Verbinden". If your desired network is not visible, wait a few seconds and refresh the page.

> [!IMPORTANT]
> The ESP32 only supports 2.4 GHz WiFi and RotorControl only supports IPv4.

Once you initiate the connection, the ESP switches to the default operating mode and attempts to connect to the selected WiFi network. The LED indicates the status of the network connection:

| LED | RotorControl Status |
| --- | ------------------- |
| ON  | **Setup mode**, WiFi not connected |
| OFF | **Default mode**, WiFi connected |
| Blinking, every 6 s | Trying to connect to WiFi |

If the LED continues blinking, it indicates a connection failure, likely due to an incorrect password.
To reset RotorControl to **setup mode**, press and hold the push button for a few seconds. The LED will blink rapidly four times to confirm the reset.

### Open UI
Once the ESP is succesfully connected, you can begin using RotorControl and access the user interface. To do so, open a browser on any device connected to the same network as the ESP and navigate to `rotor.local`. If you changed the default port, use `rotor.local:[port]` instead, replacing `[port]` with the specific port number you configured.

The hostname (default `rotor`) is used for both DHCP/DNS and mDNS. It can be changed under `Settings > System > Hostname` and takes effect after a reboot.

## Calibration
To ensure RotorControl displays the correct rotor position, calibration is required.
To calibrate, go to `Settings > Calibration > Rotor Calibration` and choose either the guided, or manual calibration process. Before, ensure the physical control unit of the rotator is calibrated, too.

The calibration voltages are the voltages measured at the ADC input (after the voltage divider).

### Voltage Divider
The rotor's position voltage is fed to the ADS1115 through a voltage divider: `Rotor -- R1 -- ADC input -- R2 -- GND`.
`Settings > Calibration > Positional Voltage` shows both the voltage at the ADC input and the voltage at the rotor connector, calculated as `U_rotor = U_adc * (R1 + R2) / R2`.
Enter your resistor values under `Settings > Calibration > Voltage Divider` (default: R1 = 100 kΩ, R2 = 35 kΩ). They only affect the displayed rotor voltage, not the calibration.

## Users & Roles
Several users can log in to the UI, each with one role:

| Role | Can do |
|---|---|
| View only | See the rotor position and state. |
| Rotate | Everything of *View only*, plus control the rotor (manual and automatic rotation, speed, favorites, lock) and the local UI and feature settings. |
| Admin | Everything, incl. system settings, calibration, I/O pins, MQTT, rotctld, user management, reboot, disconnect and firmware updates. |

Admins manage users under `Settings > Users` (up to 8 users). The controller enforces the roles on every HTTP route and on every WebSocket message, the UI only hides what a role can't use. The last admin can't be deleted or demoted.

- Login uses HTTP Basic auth, the browser asks for it. Use the user name in the header to log out or switch the user.
- Passwords are stored as salted PBKDF2-HMAC-SHA256 hashes, never in plain text.
- The WebSocket is authenticated with a single-use token from `authenticate`, passed as `ws?token=...`. Unauthenticated WebSocket connections are refused.
- After an update from a version with a single login, that login becomes the first admin. Lost the admin password? Start the setup mode and use "Zurücksetzen" there.
- Changing a user's password or role, or deleting the user, closes that user's open connections. Their browser logs in again.

## Reverse Proxy
The UI uses relative URLs only, so it can be served behind a reverse proxy, also under a sub-path. The WebSocket uses `wss://` when the page is loaded via `https://`.
The proxy must strip the sub-path and pass WebSocket upgrades through. Example for nginx, serving RotorControl at `https://example.org/rotor/`:

```nginx
location = /rotor {
    return 301 /rotor/;
}

location /rotor/ {
    proxy_pass http://rotor.local/;          # trailing slash strips /rotor/
    proxy_http_version 1.1;
    proxy_set_header Upgrade $http_upgrade;  # WebSocket at /rotor/ws
    proxy_set_header Connection "upgrade";
    proxy_set_header Host $host;
    proxy_read_timeout 1h;
    client_max_body_size 2m;                 # firmware upload
}
```

Routes in the UI use the URL hash (e.g. `/rotor/#/settings/system`). Old links like `/settings/system` are converted automatically.

## MQTT
RotorControl can publish its state to an MQTT broker and be controlled through it. Configure it under `Settings > System > MQTT`: broker host, port (default 1883), optional user and password, and a base topic (default `rotorcontrol/<hostname>`). Changes are applied immediately, the card shows whether the broker is connected. The connection is plain TCP (no TLS). Settings are stored on the device and travel over the WebSocket, so they work behind the reverse proxy as well; the password is never sent back to the UI.

| Topic | Direction | Payload |
|---|---|---|
| `<base>/status` | out, retained | `online` / `offline` (last will) |
| `<base>/state` | out, retained | JSON: `angle`, `rotation` (-1/0/1), `direction` (`ccw`/`stop`/`cw`), `autoRotating`, `target`, `speed`, `currentSpeed`, `angularSpeed`, `adcVolts`, `rotorVolts`, `adcOk`, `screenOk`, `rssi`, `uptime`, `version` |
| `<base>/angle` | out, retained | angle in degrees, e.g. `182.4` |
| `<base>/cmd` | in | JSON like the UI: `{"target": 180}`, `{"target": 10, "useOverlap": false, "useSmoothSpeed": false}`, `{"rotation": 1}`, `{"rotation": 0}`, `{"speed": 60}` |
| `<base>/set/target` | in | angle in degrees, 0 to 449 |
| `<base>/set/rotate` | in | `cw`, `ccw` or `stop` |
| `<base>/set/speed` | in | max speed in %, 0 to 100 |
| `<base>/set/stop` | in | any payload stops the rotor |

State is published on change (angle ≥ 0.5°, rotation, target or speed) at most 4 times per second, and at least every 30 s. A manual rotation (`cw`/`ccw`) started via MQTT is stopped when the broker connection is lost. The UI lock and the UI user roles do not apply to MQTT commands: anyone who can publish to the command topics can control the rotor, so restrict them with the broker's own access control.

Example: `mosquitto_pub -h broker -t rotorcontrol/rotor/set/target -m 225`

## Hamlib rotctld
RotorControl can act as a Hamlib `rotctld` server, so programs that talk to rotctld over the network (gpredict, PstRotator, rotctl, ...) can control the rotor. In Hamlib this is rotator model 2 (NET rotctl), e.g. `rotctl -m 2 -r rotor.local:4533`. Enable it under `Settings > System > Hamlib rotctld`: TCP port (default 4533), whether clients may control the rotor or only read position and status, and the park azimuth. Changes are applied immediately, the card shows the number of connected clients (up to 4; when all slots are in use, the client idle the longest is dropped).

| Command | Long form | Function |
|---|---|---|
| `P az el` | `\set_pos` | Rotate to azimuth 0 to 449 (-180 to 0 is mapped to 180 to 360), elevation is ignored. Uses the overlap region and smooth speed like the UI. |
| `p` | `\get_pos` | Current azimuth, elevation is always 0 |
| `S` | `\stop` | Stop the rotor (also allowed without control permission) |
| `K` | `\park` | Rotate to the park azimuth |
| `M dir speed` | `\move` | Manual rotation: `8`/`LEFT`/`CCW` or `16`/`RIGHT`/`CW`. Speed 1 to 100 sets the max speed, -1 keeps it. |
| `R n` | `\reset` | Stops the rotor |
| `_` | `\get_info` | Model and firmware version |
| `s` | `\get_status` | Status flags (`MOVING MOVING_AZ MOVING_LEFT`/`MOVING_RIGHT`) |
| | `\dump_state` | Protocol version 1 and limits (`min_az=0`, `max_az=449`, `rot_type=Az`) |
| `q` | | Close the connection |

The extended response protocol (`+p`, `;p`, ...) is supported. A manual rotation started with `M` is stopped when its client disconnects. Like MQTT, rotctld has no login and the UI lock does not apply: anyone who can reach the port can control the rotor, so keep it in your local network or VPN.

## Security
While RotorControl can be used to control a rotator over the internet, it is strongly recommended to do so only via a VPN connection to your network!

RotorControl itself serves plain HTTP. Logins use HTTP Basic auth, so the password is readable on the network unless the UI is served via `https://` through a reverse proxy (see [Reverse Proxy](#reverse-proxy)). The WebSocket requires a login since user roles were added, but don't expose RotorControl to the public internet without HTTPS.
