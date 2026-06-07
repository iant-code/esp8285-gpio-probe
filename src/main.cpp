/*
 * ESP8285 IO Finder
 *
 * Helps identify GPIO pins in unknown hardware.
 *
 * Serial commands (115200 baud):
 *   'i'  - Input mode  (default): reads and prints all GPIO states once per second
 *   'o'  - Output mode: strobes each GPIO HIGH for one second, printing the pin
 *          number to serial just before each strobe
 *
 * GPIO1 (TX) and GPIO3 (RX) are excluded — they carry the Serial link.
 * GPIO6-11 are tied to internal flash and are never touched.
 */

#include <Arduino.h>

// ---------------------------------------------------------------------------
// Pin list — all user-accessible GPIOs on the ESP8285, excluding Serial pins
// GPIO1 = TX, GPIO3 = RX  →  omitted to keep Serial working
// ---------------------------------------------------------------------------
static const uint8_t PINS[]    = { 0, 2, 4, 5, 12, 13, 14, 15, 16 };
static const uint8_t NUM_PINS  = sizeof(PINS) / sizeof(PINS[0]);

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
enum Mode { MODE_INPUT, MODE_OUTPUT };
static Mode currentMode = MODE_INPUT;

// Input mode
static unsigned long lastInputScan = 0;
static const unsigned long SCAN_INTERVAL_MS = 1000UL;

// Output mode
static uint8_t  outPinIndex    = 0;
static bool     strobeActive   = false;
static unsigned long strobeStart   = 0;
static unsigned long lastToggle    = 0;
static bool     toggleState    = false;
static const unsigned long STROBE_DURATION_MS = 1000UL;
static const unsigned long TOGGLE_HALF_PERIOD_MS = 5UL;  // 100 Hz → 10 ms period → 5 ms half-period

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static void releaseAllPins()
{
    for (uint8_t i = 0; i < NUM_PINS; i++) {
        // Drive low before switching to input to avoid floating drive state
        if (PINS[i] != 16) {
            digitalWrite(PINS[i], LOW);
        }
        pinMode(PINS[i], INPUT);
    }
}

static void printBanner()
{
    Serial.println(F("\n=== ESP8285 IO Finder ==="));
    Serial.println(F("Commands: 'i' = input mode (default), 'o' = output mode"));
    Serial.println(F("Excluded: GPIO1 (TX), GPIO3 (RX), GPIO6-11 (flash)"));
}

static void enterInputMode()
{
    releaseAllPins();
    currentMode  = MODE_INPUT;
    lastInputScan = 0;   // trigger an immediate scan
    Serial.println(F("\n[MODE] INPUT — scanning GPIO states every 1 s"));
}

static void enterOutputMode()
{
    releaseAllPins();
    currentMode  = MODE_OUTPUT;
    outPinIndex  = 0;
    strobeActive = false;
    Serial.println(F("\n[MODE] OUTPUT — strobing each GPIO at 100 Hz for 1 s"));
}

// ---------------------------------------------------------------------------
// Input mode: print a table of all pin states
// ---------------------------------------------------------------------------
static void printInputTable()
{
    Serial.println(F("+------+-------+"));
    Serial.println(F("| GPIO | State |"));
    Serial.println(F("+------+-------+"));
    for (uint8_t i = 0; i < NUM_PINS; i++) {
        uint8_t  pin   = PINS[i];
        int      state = digitalRead(pin);
        // Fixed-width row — pad pin number so columns stay aligned
        Serial.printf("| %-4d | %-5s |\n", pin, state ? "HIGH" : "LOW");
    }
    Serial.println(F("+------+-------+"));
}

// ---------------------------------------------------------------------------
// Output mode: non-blocking one-at-a-time strobe state machine
// ---------------------------------------------------------------------------
static void handleOutputMode()
{
    unsigned long now = millis();

    if (!strobeActive) {
        // --- start strobing the next pin ---
        uint8_t pin = PINS[outPinIndex];
        Serial.printf("[OUTPUT] GPIO%-2d — strobing at 100 Hz for 1 s\n", pin);

        releaseAllPins();           // ensure all others are safe inputs
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);

        strobeActive = true;
        toggleState  = true;
        strobeStart  = now;
        lastToggle   = now;

    } else {
        // --- toggle at 100 Hz ---
        if (now - lastToggle >= TOGGLE_HALF_PERIOD_MS) {
            lastToggle  = now;
            toggleState = !toggleState;
            digitalWrite(PINS[outPinIndex], toggleState ? HIGH : LOW);
        }

        // --- check whether the full strobe period has elapsed ---
        if (now - strobeStart >= STROBE_DURATION_MS) {
            uint8_t pin = PINS[outPinIndex];
            digitalWrite(pin, LOW);
            pinMode(pin, INPUT);

            strobeActive = false;
            outPinIndex  = (outPinIndex + 1) % NUM_PINS;
        }
    }
}

// ---------------------------------------------------------------------------
// Setup / Loop
// ---------------------------------------------------------------------------
void setup()
{
    Serial.begin(115200);
    delay(200);         // let the UART settle after boot noise
    printBanner();
    enterInputMode();
}

void loop()
{
    // --- process serial commands (non-blocking) ---
    while (Serial.available()) {
        char c = static_cast<char>(Serial.read());
        if (c == 'i') {
            if (currentMode != MODE_INPUT) {
                enterInputMode();
            }
        } else if (c == 'o') {
            if (currentMode != MODE_OUTPUT) {
                enterOutputMode();
            }
        }
    }

    // --- mode-specific work ---
    if (currentMode == MODE_INPUT) {
        unsigned long now = millis();
        if (now - lastInputScan >= SCAN_INTERVAL_MS) {
            lastInputScan = now;
            printInputTable();
        }
    } else {
        handleOutputMode();
    }
}
