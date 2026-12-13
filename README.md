# MYOSA motion monitor

[Open the motion dashboard](https://bhavi-1266.github.io/Myosa/)

MYOSA records acceleration and counts steps on an ESP32 wearable. The React dashboard displays sessions from Firebase Realtime Database. It opens with a labeled synthetic recording so the graphs can be explored without a connected device. Select **Firebase** and sign in with an authorized email/password monitoring account to view device sessions and use the buzzer and step-count controls.

## Hardware
- ESP32 DevKit (WiFi capable)
- MPU6050 accelerometer/gyroscope (I2C)
- 0.96" OLED display compatible with `oled.h` driver (SSD1306 class interface)
- Buzzer on GPIO 12
- Jumper wires and breadboard

### Wiring
- I2C: `MPU6050.SDA → ESP32 GPIO 21`, `MPU6050.SCL → ESP32 GPIO 22` (default Wire pins)
- VCC/GND: match board requirements (typically 3.3V to both OLED and MPU6050)
- OLED: I2C shared with MPU6050
- Buzzer: `+ → ESP32 GPIO 12`, `- → GND` (use appropriate resistor/transistor if needed)

## Cloud prerequisites (Firebase)
1. Create a Firebase project.
2. Enable Realtime Database and configure access rules for your project.
3. Enable Email/Password authentication. Create separate device and monitoring accounts with the required database permissions.
4. Note the following values for the firmware:
   - API key
   - Database URL (e.g. `https://<project-id>-default-rtdb.firebaseio.com`)
   - Email and password for the device user

### RTDB paths used by the firmware
- `/initialSessionID` (int) → firmware reads/increments and builds a path like `/DataCollection/Session_<n>`
- `/DataCollection/Session_<n>/sensorData` (pushed batches of `{uptime_ms: acceleration_g}`)
- `/DataCollection/Session_<n>/stepCount` (int)
- `/DataCollection/Session_<n>/lastUpload` (server timestamp in milliseconds)
- `/StepDetect` (bool) → toggles local step counting mode
- `/FindMy` (bool) → when true, device buzzes and resets the flag to false

Security note: For production, lock down RTDB rules. Do not keep API keys or credentials in public repos.

## Firmware (ESP32) setup
Target sketch: `Project_code/Main_code/Main_code.ino`

### Arduino IDE configuration
- Board: ESP32 Dev Module (install ESP32 core via Boards Manager)
- Upload speed: 921600 (or reliable default)
- Partition scheme: Default
- PSRAM: Disabled (unless your board has it)

### Libraries (Library Manager or GitHub)
- `FirebaseESP32` (Mobizt)
- `WiFi` (bundled with ESP32 core)
- `Wire` (bundled)
- `oled` driver compatible with `SSD1306` interface used in code as `oLed` and `SSD1306_WHITE`
- `ArduinoJson` (indirectly used via Firebase JSON helpers; typically bundled with FirebaseESP32)

### Configure and flash
Copy `Project_code/Main_code/device_config.example.h` to `device_config.h` beside the sketch. Fill in the Wi-Fi and Firebase fields locally. The example builds in offline mode. Initialize `/initialSessionID` to an integer in the RTDB before the first upload. Flash `Project_code/Main_code/Main_code.ino` and open the serial monitor at 115200 baud.

The primary sketch starts sensing after sensor calibration while Wi-Fi connects asynchronously. It retries a lost network every 15 seconds and retains the latest 300 samples in RAM. Longer outages overwrite older samples. Successful batches set a Firebase server timestamp at `lastUpload`. Older sketches lack this field, so their upload time displays as unknown. A separate FreeRTOS task handles Wi-Fi association, authentication and synchronous database requests so an unreachable cloud service cannot hold up the sensor loop. Local step counting starts enabled and follows the stored control flag once connected. Earlier experimental sketches are under `Project_code/`.

## Dashboard development

From `AppCode/` with Node 22.12 or newer:

```sh
npm ci
npm run dev
```

`npm run build` creates a static site in `AppCode/dist/`. Use `npm run preview` to inspect the production build. The web client's Firebase project configuration is in `AppCode/src/database.js`. Reads and device commands use the configured database rules.

The acceleration trace uses elapsed seconds and supports 15-second, 60-second and full-session views. The amplitude distribution, peak and CSV export cover the entire selected recording. The client reads a shallow session index and subscribes to the selected recording. Both timestamp maps and pushed batches are supported.

## GitHub Pages

The publishing source is the root of the `gh-pages` branch. The workflow builds pull requests. On a push to `main`, it updates that branch with the production build and requests publication. Relative asset URLs support the repository subpath. The deployed artifact contains the built frontend. Optional Firebase Hosting uses the same `dist` directory.

## Safety and security
- Do not publish real credentials. Use environment-specific secrets.
- Tighten RTDB security rules for production.
- Thresholds for seizure/fall detection are tuned for testing; validate clinically before real-world use.
