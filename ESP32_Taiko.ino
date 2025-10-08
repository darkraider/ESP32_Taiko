#include "USB.h"
#include "USBHIDKeyboard.h"

// --- Pin and Channel Configuration ---
#define CHANNELS 4
const int INPUT_PINS[4] = {4, 5, 6, 7}; // L_DON, L_KAT, R_DON, R_KAT
const char DRUM_KEYS[4] = {'f', 'd', 'j', 'k'};

// --- Sensitivity Multipliers ---
// Fine-tune these values to balance the response between different pads.
const double DRUM_SENS[4] = {1.0, 1.0, 1.0, 1.0};

// --- Dynamic Threshold and Hit Detection Parameters (from luicat/arduinotaikocontroller) ---
// The absolute minimum level for a hit to be considered, preventing noise from triggering.
const int MIN_THRESHOLD = 200; 
// When a hit occurs, the new threshold will be set to (hit_level * K_THRESHOLD). (e.g., 1.5 = 150%)
const float K_THRESHOLD = 1.5;
// In each loop cycle, the threshold decays by this ratio. (e.g., 0.99 = 1% decay per loop)
// A smaller value means the threshold drops faster, making the controller more sensitive sooner.
const float K_DECAY = 0.99; 

// --- Key Hold Timing ---
// Hold time of a key in microseconds after a hit. 15000us = 15ms.
const int HOLD_DURATION = 15000;

// --- Global State Variables ---
USBHIDKeyboard Keyboard;

// The dynamicThreshold changes constantly based on drum activity.
// It spikes after a hit and slowly decays, making the system less sensitive
// right after a hit to prevent ghost notes.
float dynamicThreshold = 20.0;

// Used to calculate the time elapsed in each loop cycle.
unsigned long startTime = 0;
unsigned long endTime = 0;
unsigned long delta = 0;

// --- DrumPiece Data Structure ---
// This struct holds all the state information for a single drum pad.
struct DrumPiece {
  // Configuration (set once in setup)
  int inputPin;
  char drumKey;
  double sens;

  // Real-time State (changes every loop)
  int rawIntensity;       // Stores the latest raw value from analogRead().
  double level;           // The calculated "hit level" based on the *change* in rawIntensity.
  long holdTimeRemaining; // Countdown timer for the key hold duration (in microseconds).
  bool isHeld;            // True if the key for this piece is currently being held down.
};

// Array to hold the state for all our drum pieces.
DrumPiece pieces[CHANNELS];


// =================================================================
// SETUP FUNCTION - Runs once when the controller powers on.
// =================================================================
void setup() {
  // Initialize each drum piece with its configuration.
  for (int i = 0; i < CHANNELS; i++) {
    pieces[i].inputPin = INPUT_PINS[i];
    pieces[i].drumKey = DRUM_KEYS[i];
    pieces[i].sens = DRUM_SENS[i];
    
    // Initialize real-time state variables.
    pieces[i].holdTimeRemaining = 0;
    pieces[i].isHeld = false;
    
    // Set the pin mode for the sensor input.
    pinMode(pieces[i].inputPin, INPUT);

    // Take an initial reading to prevent a huge spike on the first loop.
    pieces[i].rawIntensity = analogRead(pieces[i].inputPin); 
    pieces[i].level = 0.0;
  }

  Serial.begin(250000);
  Keyboard.begin();
  USB.begin();
}


// =================================================================
// MAIN LOOP - Runs continuously.
// =================================================================
void loop() {
  // --- Timing Calculation ---
  // Calculate `delta`, the time it took to complete the last loop.
  // This is used to accurately decrease the hold timers.
  endTime = micros();
  delta = endTime - startTime;
  startTime = micros();

  // --- Core Logic ---
  // 1. Decay the dynamic threshold slightly.
  dynamicThreshold *= K_DECAY;
  // Ensure the threshold doesn't fall below our absolute minimum.
  if (dynamicThreshold < MIN_THRESHOLD) {
    dynamicThreshold = MIN_THRESHOLD;
  }

  // 2. Read sensors and update the state of each drum piece.
  updateDrumState();

  // 3. Decide which hit (if any) was the intended one and press the key.
  handleKeyboardPress();

  // Optional: Print debug info to the serial monitor.
  // printDebug(); 
}


// =================================================================
// UPDATE DRUM STATE - Reads sensors and manages timers.
// =================================================================
void updateDrumState() {
  for (int i = 0; i < CHANNELS; i++) {
    // Store the previous reading before getting a new one.
    int prevRaw = pieces[i].rawIntensity;
    pieces[i].rawIntensity = analogRead(pieces[i].inputPin);

    // Calculate the "level" as the absolute difference (rate of change)
    // between the last reading and the current one, scaled by sensitivity.
    // This is much better at detecting sharp impacts than a raw value.
    pieces[i].level = abs(pieces[i].rawIntensity - prevRaw) * pieces[i].sens;

    // --- Manage Key Hold/Release Logic ---
    if (pieces[i].isHeld) {
      pieces[i].holdTimeRemaining -= delta; // Decrease timer by loop duration.

      if (pieces[i].holdTimeRemaining <= 0) {
        pieces[i].holdTimeRemaining = 0;
        pieces[i].isHeld = false;
        Keyboard.release(pieces[i].drumKey);
      }
    }
  }
}


// =================================================================
// HANDLE KEYBOARD PRESS - Implements the "Winner-Take-All" logic.
// =================================================================
void handleKeyboardPress() {
  int winnerIndex = -1;
  double maxLevel = 0.0;

  // 1. Find the "winner": the single piece with the highest hit level in this cycle.
  for (int i = 0; i < CHANNELS; i++) {
    if (pieces[i].level > maxLevel) {
      maxLevel = pieces[i].level;
      winnerIndex = i;
    }
  }

  // 2. Check if the winner is a valid hit.
  // The hit must be above the current dynamic threshold and not on cooldown.
  if (winnerIndex != -1 && maxLevel > dynamicThreshold && !pieces[winnerIndex].isHeld) {
    
    // --- We have a valid hit! ---
    DrumPiece& winner = pieces[winnerIndex];

    // 3. Press the key for the winning piece.
    Keyboard.press(winner.drumKey);
    winner.isHeld = true;

    // 4. Spike the dynamic threshold to prevent ghost notes from the same hit.
    // The new threshold is set higher than the peak of the hit we just registered.
    dynamicThreshold = max(dynamicThreshold, (float)(maxLevel * K_THRESHOLD));
    
    // 5. Put ALL pieces on a global cooldown.
    // This is the core of the crosstalk rejection. It ensures that any lingering
    // vibrations from the main hit don't trigger adjacent pads.
    for (int i = 0; i < CHANNELS; i++) {
      pieces[i].holdTimeRemaining = HOLD_DURATION;
    }
  }
}

// =================================================================
// DEBUG FUNCTION (Optional)
// =================================================================
void printDebug(){
  // To use this, uncomment `printDebug();` in the main loop().
  // This prints the level of each sensor and the current dynamic threshold.
  // Very useful for tuning your sensitivity and threshold constants!
  Serial.print("L-Don:"); Serial.print(pieces[0].level);
  Serial.print("\t L-Kat:"); Serial.print(pieces[1].level);
  Serial.print("\t R-Don:"); Serial.print(pieces[2].level);
  Serial.print("\t R-Kat:"); Serial.print(pieces[3].level);
  Serial.print("\t Threshold:"); Serial.println(dynamicThreshold);
}