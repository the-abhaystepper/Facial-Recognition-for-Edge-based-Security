// --- CONFIGURATION ---
#define LED_ON_STATE HIGH  // Change to LOW if your LEDs are connected to 5V (Common Anode)
const int SIGNAL_THRESHOLD = 300; 

// Pin Definitions
const int UNLOCK_IN_PIN = A0;      
const int LOCKDOWN_IN_PIN = A1;    
const int RED_LED_PIN = 9;   // Red LED for Lockdown
const int GREEN_LED_PIN = 10; // Green LED for Unlock

bool isUnlocked = false;
bool isLockdown = false;

// Function to control individual LEDs
void updateLEDs(bool red, bool green) {
  digitalWrite(RED_LED_PIN, red ? LED_ON_STATE : !LED_ON_STATE);
  digitalWrite(GREEN_LED_PIN, green ? LED_ON_STATE : !LED_ON_STATE);
}

void setup() {
  Serial.begin(9600);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);
  
  // Power-on Test: Blink both LEDs to confirm hardware
  Serial.println(">>> Testing LEDs...");
  updateLEDs(true, false); delay(500); // Red ON
  updateLEDs(false, true); delay(500); // Green ON
  updateLEDs(false, false); // Both OFF
  
  Serial.println(">>> Nano Actuator Ready.");
}

void loop() {
  int unlockRaw = analogRead(UNLOCK_IN_PIN);
  int lockdownRaw = analogRead(LOCKDOWN_IN_PIN);

  bool supervisorUnlock = (unlockRaw > SIGNAL_THRESHOLD);
  bool supervisorLockdown = (lockdownRaw > SIGNAL_THRESHOLD);

  if (supervisorLockdown) {
    if (!isLockdown) {
      Serial.println("STATUS: LOCKDOWN (RED ON)");
      isLockdown = true;
      isUnlocked = false;
    }
    updateLEDs(true, false); // Red Only
  } 
  else if (supervisorUnlock) {
    if (!isUnlocked) {
      Serial.println("STATUS: UNLOCKED (GREEN ON)");
      isUnlocked = true;
      isLockdown = false;
    }
    updateLEDs(false, true); // Green Only
  } 
  else {
    if (isLockdown || isUnlocked) {
      Serial.println("STATUS: STANDBY");
      isLockdown = false;
      isUnlocked = false;
    }
    updateLEDs(false, false); // All OFF
  }
  
  delay(100);
}





