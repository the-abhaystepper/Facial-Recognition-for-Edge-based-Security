
#define LED_ON_STATE HIGH 
const int SIGNAL_THRESHOLD = 300; 

//Pin Definitions
const int UNLOCK_IN_PIN = A0;      
const int LOCKDOWN_IN_PIN = A1;    
const int RED_LED_PIN = 9;   //Lockdown
const int GREEN_LED_PIN = 10; //Unlock

bool isUnlocked = false;
bool isLockdown = false;

void updateLEDs(bool red, bool green) {
  digitalWrite(RED_LED_PIN, red ? LED_ON_STATE : !LED_ON_STATE);
  digitalWrite(GREEN_LED_PIN, green ? LED_ON_STATE : !LED_ON_STATE);
}

void setup() {
  Serial.begin(9600);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(UNLOCK_IN_PIN, INPUT);
  pinMode(LOCKDOWN_IN_PIN, INPUT);
  
  //Power on Test
  Serial.println("Testing LEDs...");
  updateLEDs(true, false); delay(500); 
  updateLEDs(false, true); delay(500); 
  updateLEDs(false, false);
  
  Serial.println("Actuator Ready. Monitoring Signals...");
}

void loop() {
  int unlockRaw = analogRead(UNLOCK_IN_PIN);
  int lockdownRaw = analogRead(LOCKDOWN_IN_PIN);

  // Debugging: Print values every second
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint > 1000) {
    Serial.print("Signals - Unlock: "); Serial.print(unlockRaw);
    Serial.print(" | Lockdown: "); Serial.println(lockdownRaw);
    lastPrint = millis();
  }

  bool supervisorUnlock = (unlockRaw > SIGNAL_THRESHOLD);
  bool supervisorLockdown = (lockdownRaw > SIGNAL_THRESHOLD);

  if (supervisorLockdown) {
    if (!isLockdown) {
      Serial.println(">>> EVENT: LOCKDOWN SIGNAL RECEIVED");
      isLockdown = true;
      isUnlocked = false;
    }
    updateLEDs(true, false); 
  } 
  else if (supervisorUnlock) {
    if (!isUnlocked) {
      Serial.println(">>> EVENT: UNLOCK SIGNAL RECEIVED");
      isUnlocked = true;
      isLockdown = false;
    }
    updateLEDs(false, true); 
  } 
  else {
    if (isLockdown || isUnlocked) {
      Serial.println(">>> STATUS: STANDBY");
      isLockdown = false;
      isUnlocked = false;
    }
    updateLEDs(false, false);
  }
  
  delay(100);
}





