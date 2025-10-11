#include "switch_ESP32.h"

// --- Pin and Channel Configuration ---
#define CHANNELS 4
const int INPUT_PINS[4] = {4, 5, 6, 7}; // L_DON, L_KAT, R_DON, R_KAT

const float pieceSensitivity[4] = {0.9, 1.2, 1.0, 0.8};

// --- Nintendo Switch Button Mapping ---
const NSButtons DRUM_BUTTONS[4] = {
    NSButton_B, // L_DON (Red - Center Left)
    NSButton_Y, // L_KAT (Blue - Rim Left)
    NSButton_A, // R_DON (Red - Center Right)
    NSButton_X  // R_KAT (Blue - Rim Right)
};

// --- Algorithm Parameters (from LeonardoTaiko.ino) ---
const float MIN_THRESHOLD = 200.0;   // The minimum analog value to trigger a hit detection cycle. Adjust based on your sensors' noise level.
const int CD_LENGTH = 10;           // Buffer loop times. A lower value means less latency but a higher risk of missing the true peak.
const float K_DECAY = 0.99;         // Decay speed of the dynamic threshold.
const float K_INCREASE = 0.8;       // Sets the new threshold to 80% of the peak hit value.
const int OUTPUT_DURATION_NS = 20;  // How long a button press should be held (in milliseconds).

// --- Global State Variables ---
NSGamepad Gamepad;
float threshold = MIN_THRESHOLD; //
const int BUFFER_SIZE = CD_LENGTH * CHANNELS; //
int buffer[BUFFER_SIZE]; //

// --- DrumPiece Data Structure ---
struct DrumPiece {
    // Configuration
    int inputPin;
    NSButtons drumButton;
    float sens;

    // Real-time State
    unsigned long releaseTime; // Timestamp for when the button should be released.
    bool isPressed;          // Tracks if the button is currently held down.
};

DrumPiece pieces[CHANNELS];

// =================================================================
// SETUP FUNCTION
// =================================================================
void setup() {
    for (int i = 0; i < CHANNELS; i++) {
        pieces[i].inputPin = INPUT_PINS[i];
        pieces[i].drumButton = DRUM_BUTTONS[i];
        pieces[i].releaseTime = 0;
        pieces[i].isPressed = false;
        pieces[i].sens = pieceSensitivity[i];
        pinMode(pieces[i].inputPin, INPUT);
    }

    Serial.begin(250000);
    Gamepad.begin(); //
    USB.begin();
}

// =================================================================
// MAIN LOOP
// =================================================================
void loop() {
    // --- Asynchronously release buttons ---
    handleButtonReleases();

    // --- Dynamic Threshold Decay ---
    if (threshold > MIN_THRESHOLD) {
        threshold *= K_DECAY; //
    } else {
        threshold = MIN_THRESHOLD; //
    }

    // --- Hit Detection ---
    bool hitDetected = false;
    for (int i = 0; i < CHANNELS; i++) {
        if (analogRead(pieces[i].inputPin) > threshold) {
            hitDetected = true; //
            break; 
        }
    }

    // --- Buffering and Winner-Take-All Logic ---
    if (hitDetected) {
        // 1. Fill the buffer to find the true peak
        int bufferIndex = 0;
        while (bufferIndex < BUFFER_SIZE) { //
            for (int i = 0; i < CHANNELS; i++) {
                if(bufferIndex < BUFFER_SIZE) {
                    buffer[bufferIndex] = analogRead(pieces[i].inputPin) * pieces[i].sens;
                    bufferIndex++;
                }
            }
        }

        // 2. Find the winner (the sensor with the highest reading in the buffer)
        int peakValue = 0;
        int winnerIndex = -1;
        for (int i = 0; i < BUFFER_SIZE; i++) { //
            if (buffer[i] > peakValue) {
                peakValue = buffer[i];
                winnerIndex = i % CHANNELS; // The index of the winning sensor
            }
        }
        
        // 3. Process the hit if the peak value is significant
        if (winnerIndex != -1 && !pieces[winnerIndex].isPressed) {
            DrumPiece& winner = pieces[winnerIndex];

            // Press the button and set its release time
            Gamepad.press(winner.drumButton); //
            winner.isPressed = true;
            winner.releaseTime = millis() + OUTPUT_DURATION_NS;

            // 4. Update the dynamic threshold to prevent double hits
            threshold = peakValue * K_INCREASE; //
        }
    }

    // This is required by the library to send the controller state to the Switch.
    Gamepad.loop(); //
    // printDebug(); // Uncomment for debugging
}

// =================================================================
// HANDLE BUTTON RELEASES - Manages button release timers.
// =================================================================
void handleButtonReleases() {
    unsigned long currentTime = millis();
    for (int i = 0; i < CHANNELS; i++) {
        if (pieces[i].isPressed && currentTime >= pieces[i].releaseTime) {
            Gamepad.release(pieces[i].drumButton); //
            pieces[i].isPressed = false;
        }
    }
}

// =================================================================
// DEBUG FUNCTION (Optional)
// =================================================================
void printDebug() {
    Serial.print("A0:"); Serial.print(analogRead(INPUT_PINS[0]));
    Serial.print("\t A1:"); Serial.print(analogRead(INPUT_PINS[1]));
    Serial.print("\t A2:"); Serial.print(analogRead(INPUT_PINS[2]));
    Serial.print("\t A3:"); Serial.print(analogRead(INPUT_PINS[3]));
    Serial.print("\t Threshold:"); Serial.println(threshold);
}