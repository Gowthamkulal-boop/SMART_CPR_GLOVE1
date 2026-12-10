# Smart CPR Glove — GitHub Project

**Board:** ESP32-C3 SuperMini  
**Team:** Echo Waves  
**Project type:** Educational IoT prototype

This repository contains the ESP32 firmware and a GitHub Pages information/learning website. The ESP32 serves the live dashboard locally to phones connected to its Wi-Fi network.

## Features
- FSR raw sensor monitoring
- Experimental low / in-range / high signal alerts
- Compression event counter using press/release detection
- RGB-style discrete LED feedback and active buzzer
- OLED readout
- Mobile-friendly live dashboard hosted by ESP32
- Live pressure-sensor graph
- Performance analytics: count, elapsed session time, average ADC reading, low/high sample totals, last event
- Alert history in the dashboard
- CSV export of recent sensor samples
- Learning and instructions section

## Important architecture detail
GitHub Pages is a static hosting service. It cannot directly receive live sensor data from the ESP32. In this project:
- GitHub Pages hosts the public project information and learning page (`docs/`).
- The ESP32 hosts the live dashboard on the local network, so a phone on the same Wi-Fi can view live readings.

This version supports local monitoring, not monitoring from anywhere over the internet. Remote access requires a secure cloud backend and authenticated data transport.

## Hardware pin map
| Component | ESP32-C3 GPIO |
|---|---:|
| FSR divider midpoint | GPIO0 (ADC1) |
| Blue LED | GPIO1 |
| Green LED | GPIO3 |
| Red LED | GPIO4 |
| Active buzzer module | GPIO10 |
| OLED SDA | GPIO6 |
| OLED SCL | GPIO7 |
| OLED VCC/GND | 3V3/GND |

Use one 220–330 Ω resistor in series with each discrete LED. The pin map assumes the LEDs are wired active-high (GPIO -> resistor -> LED anode; cathode -> GND). For a common-anode RGB LED, the output logic must be inverted.

### FSR voltage divider
`3V3 -> FSR -> junction -> 10 kΩ resistor -> GND`
Connect the junction to GPIO0. Keep the ADC input between 0 and 3.3 V.

### OLED
The sketch expects an SSD1306 128x64 I2C display at address `0x3C`. If your display uses `0x3D`, change `OLED_ADDRESS`.

## Arduino IDE setup
1. Install Espressif's ESP32 board package.
2. Select **ESP32C3 Dev Module** or the matching ESP32-C3 SuperMini board entry.
3. Install **Adafruit GFX Library** and **Adafruit SSD1306** from Library Manager.
4. Open `firmware/Smart_CPR_Glove_ESP32C3.ino`.
5. Select the correct serial port and upload. If required, enable USB CDC On Boot in Tools.
6. Open Serial Monitor at 115200 baud.

## Mobile monitoring
Default hotspot:
- SSID: `SmartCPR_Glove`
- Password: `CPRglove123`
- Open `http://192.168.4.1`

Change the password in the sketch before presenting. Alternatively, enter your Wi-Fi router credentials in `WIFI_SSID` and `WIFI_PASSWORD`; the board will join that network if available and print its IP address in Serial Monitor. Connect the phone to the same router and open that IP.

## GitHub Pages setup
1. Create a repository named `Smart-CPR-Glove`.
2. Upload `README.md`, `firmware/`, and `docs/`.
3. In repository Settings -> Pages, choose **Deploy from a branch**.
4. Choose branch `main` and folder `/docs`, then Save.
5. GitHub will show the public project learning-site URL after deployment.

The GitHub Pages site is informational. Open the ESP32 local address for live monitoring.

## Threshold calibration
The values in the firmware (`LOW_SIGNAL_LIMIT`, `HIGH_SIGNAL_LIMIT`, `PRESS_START_LIMIT`, `RELEASE_LIMIT`) are placeholders. Observe idle and pressed ADC readings on a safe test fixture and adjust for your specific FSR, resistor and mounting. The counter detects a threshold crossing followed by release; it does not validate CPR technique.

## Safety and limitations
This is not a medical device. FSR raw ADC values do not establish calibrated force, compression depth, rate, recoil or CPR quality. Do not use the glove on a person or to guide real CPR. Use a training manikin/fixture and qualified instructor for demonstrations. In an emergency, contact local emergency services and follow certified CPR training.

## AI status
This repository currently uses transparent threshold rules, not a trained AI model. A real ML feature requires a labelled dataset, a defined safe task, train/test separation, evaluation and validation. Do not claim AI-based medical assessment from threshold logic.
