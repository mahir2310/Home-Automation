#include <SoftwareSerial.h>
#include <avr/wdt.h>
#include <RTClib.h>

RTC_DS3231 rtc;

// Phone lists
String onPhone[] = {"","", "", ""};
int onPhoneLength = sizeof(onPhone) / sizeof(onPhone[0]);

String offPhone[] = { "+", "+","+","+"};
int offPhoneLength = sizeof(offPhone) / sizeof(offPhone[0]);

// GSM Pins
#define rxPin 2
#define txPin 3
SoftwareSerial sim900A(rxPin, txPin);

// Relay Pins
#define relayMotor 9
#define relayBulb1 6
#define relayBulb2 7

// Auto-off motor timer
unsigned long pumpStartTime = 0;
const unsigned long AUTO_OFF_TIME = 15UL * 60UL * 1000UL; 
boolean relayMotorState = 1;


// ***** NEW CODE ADDED *****
// Blink system variables
bool blinkActive = false;
unsigned long blinkStartTime = 0;
unsigned long lastBlinkChange = 0;
bool blinkState = false;
const unsigned long BLINK_DURATION = 30000;   // 30 seconds
const unsigned long BLINK_INTERVAL = 5000;    // 5 seconds
// ***** NEW CODE ADDED *****


// Software RTC
struct RTCtime {
  int year, month, day, hour, minute, second;
};

RTCtime baseTime;
unsigned long baseMillis = 0;
bool timeSynced = false;

// GSM sync retry
const int MAX_RETRIES = 5;
int retryCount = 0;


// ---------- SETUP ----------
void setup() {

    pinMode(relayMotor, OUTPUT);
    pinMode(relayBulb1, OUTPUT);
    pinMode(relayBulb2, OUTPUT);

    Serial.begin(115200);
    sim900A.begin(9600);

    digitalWrite(relayMotor, HIGH);
    digitalWrite(relayBulb1, HIGH);
    digitalWrite(relayBulb2, HIGH);

    Serial.println(F("🔌 System booting..."));

    if (!rtc.begin()) {
        Serial.println(F("⚠️ RTC not found!"));
    }

    initGSM();

    if (syncTimeFromRTC()) {
        Serial.println(F("✅ Time loaded from RTC"));
    } 
    else {
        while (!timeSynced) {

            if (syncTimeFromGSM_andUpdateRTC()) {
                Serial.println(F("✅ Time sync successful from GSM"));
            } 
            else {

                retryCount++;

                if (retryCount >= MAX_RETRIES) {
                    resetArduino();
                }

                resetGSM();
                delay(5000);
            }
        }
    }
}


// ---------- LOOP ----------
void loop() {

    checkGSM();

    while (sim900A.available()) {

        String response = sim900A.readStringUntil('\n');
        response.trim();

        if (response.indexOf("+CLIP:") != -1) {
            handleIncomingCall(response);
        }
    }

    checkAutoOff();

    // ***** NEW CODE ADDED *****
    handleBlinking();
    // ***** NEW CODE ADDED *****

    if (timeSynced) {

      RTCtime now = getCurrentTime();

      controlBulbs(now.hour, now.minute);
    }
}


// ---------- RTC ----------
bool syncTimeFromRTC() {

    DateTime now = rtc.now();

    if (now.year() < 2024) {
        return false;
    }

    baseTime = {now.year(), now.month(), now.day(), now.hour(), now.minute(), now.second()};
    baseMillis = millis();
    timeSynced = true;

    return true;
}

bool syncTimeFromGSM_andUpdateRTC() {

    if (syncTimeFromGSM()) {

        rtc.adjust(DateTime(baseTime.year, baseTime.month, baseTime.day,
                            baseTime.hour, baseTime.minute, baseTime.second));

        return true;
    }

    return false;
}


bool syncTimeFromGSM() {

    sim900A.println("AT+CLTS=1");
    delay(500);

    sim900A.println("AT&W");
    delay(500);

    sim900A.println("AT+CFUN=1,1"); 
    delay(7000);

    unsigned long start = millis();

    while (millis() - start < 60000) {

        sim900A.println("AT+CCLK?");
        delay(1000);

        if (sim900A.find("+CCLK:")) {

            String resp = sim900A.readStringUntil('\n');

            int y = resp.substring(2,4).toInt();
            int M = resp.substring(5,7).toInt();
            int d = resp.substring(8,10).toInt();
            int h = resp.substring(11,13).toInt();
            int m = resp.substring(14,16).toInt();
            int s = resp.substring(17,19).toInt();

            int fullYear = 2000 + y;

            if (fullYear < 2024) {
                return false;
            }

            baseTime = {fullYear, M, d, h, m, s};
            baseMillis = millis();
            timeSynced = true;
            retryCount = 0;

            return true;
        }
    }

    return false;
}


RTCtime getCurrentTime() {

  DateTime now = rtc.now();

  baseTime = {now.year(), now.month(), now.day(), now.hour(), now.minute(), now.second()};

  return baseTime;
}



// ---------- BULB CONTROL ----------
void controlBulbs(int hour, int minute) {

    // ***** MODIFIED *****
    if (blinkActive) return;  // do not interfere while blinking
    // ***** MODIFIED *****

    bool bulb1On = (hour >= 18 || hour < 1);
    bool bulb2On = (hour >= 18 || hour < 6);

    digitalWrite(relayBulb1, bulb1On ? LOW : HIGH);
    digitalWrite(relayBulb2, bulb2On ? LOW : HIGH);
}



// ---------- MOTOR CONTROL ----------
void handleIncomingCall(String response) {

    int startIndex = response.indexOf('"') + 1;
    int endIndex = response.indexOf('"', startIndex);

    if (startIndex > 0 && endIndex > startIndex) {

        String callerNumber = response.substring(startIndex, endIndex);

        Serial.println("📞 Incoming call from: " + callerNumber);

        if (checkOnPhoneNumber(callerNumber)) {

            control_relay(1);
            Serial.println(F("Motor ON"));
        }

        else if (checkOffPhoneNumber(callerNumber)) {

            control_relay(2);

            // ***** NEW CODE ADDED *****
            startBlinking();
            // ***** NEW CODE ADDED *****

            Serial.println(F("Motor OFF"));
        }

        endCall();
    }
}


void control_relay(int relay) {

    relayMotorState = (relay == 1) ? 0 : 1;

    digitalWrite(relayMotor, relayMotorState);

    if (relay == 1) pumpStartTime = millis();
}


void checkAutoOff() {

    if (relayMotorState == 0) {

        unsigned long elapsedTime = millis() - pumpStartTime;

        if (elapsedTime >= AUTO_OFF_TIME) {

            Serial.println(F("Motor auto OFF"));

            control_relay(2);
        }
    }
}



// ***** NEW CODE ADDED *****
// ---------- BLINK SYSTEM ----------
void startBlinking() {

    blinkActive = true;
    blinkStartTime = millis();
    lastBlinkChange = millis();
    blinkState = false;

    Serial.println("Blinking started");
}


void handleBlinking() {

    if (!blinkActive) return;

    unsigned long currentTime = millis();

    if (currentTime - blinkStartTime >= BLINK_DURATION) {

        blinkActive = false;

        Serial.println("Blinking finished");

        return;
    }

    if (currentTime - lastBlinkChange >= BLINK_INTERVAL) {

        lastBlinkChange = currentTime;

        blinkState = !blinkState;

        if (blinkState) {

            digitalWrite(relayBulb1, LOW);
            digitalWrite(relayBulb2, HIGH);
        }
        else {

            digitalWrite(relayBulb1, HIGH);
            digitalWrite(relayBulb2, LOW);
        }
    }
}
// ***** NEW CODE ADDED *****



// ---------- GSM ----------
void initGSM() {

    delay(2000);

    sim900A.println("AT");
    delay(1000);

    sim900A.println("AT+CLIP=1");
    delay(1000);
}

void endCall() {

    delay(500);
    sim900A.println("ATH");
}

bool isGSMReady() {

    sim900A.println("AT");
    delay(500);

    return sim900A.find("OK");
}


void checkGSM() {

    static unsigned long lastCheck = 0;

    if (millis() - lastCheck > 5000) {

        lastCheck = millis();

        if (!isGSMReady()) {

            resetGSM();

            if (!isGSMReady()) resetArduino();
        }
    }
}


void resetGSM() {

    sim900A.println("AT+CFUN=0");
    delay(3000);

    sim900A.println("AT+CFUN=1");
    delay(5000);
}

void resetArduino() {

    wdt_enable(WDTO_15MS);

    while (1);
}



// ---------- PHONE LIST ----------
bool checkOnPhoneNumber(String phoneNumber) {

    for (int i = 0; i < onPhoneLength; i++) {

        if (onPhone[i] == phoneNumber) return true;
    }

    return false;
}

bool checkOffPhoneNumber(String phoneNumber) {

    for (int i = 0; i < offPhoneLength; i++) {

        if (offPhone[i] == phoneNumber) return true;
    }

    return false;
}