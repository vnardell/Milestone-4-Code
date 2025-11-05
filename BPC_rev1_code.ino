const int pushButton = 2;
const int pressureSensor = A0;
const int oscillometricSensor = A1;
const int airPump = 4;
const int airValve = 8;

// Voltage to mmHg calibration constants
const float V_at_200mmHg = 4.05;  
const float V_at_0mmHg = 1.07;     
const float VREF = 5.0;            
const float ADC_MAX = 1023.0;  
bool buttonPreviouslyReleased = true;

// Calculate conversion constants: mmHg = m * V + b
const float m = 200.0 / (V_at_200mmHg - V_at_0mmHg); 
const float b = 0.0 - m * V_at_0mmHg;                 

const int MAX_SAMPLES = 38; 
const int SETTLING_SAMPLES = 3;
int pressureValues[MAX_SAMPLES];
int amplitudeValues[MAX_SAMPLES];
int sampleCount = 0;

enum State {IDLE, INFLATING, MEASURING, COMPLETE};
State currentState = IDLE;

const int TARGET_PRESSURE_ADC = 800 - 67; // Target inflation pressure

// Heartbeat detection variables
unsigned long lastBeatTime = 0;
unsigned long beatTimes[20];
int beatCount = 0;

void setup() {
  Serial.begin(9600);
  pinMode(pushButton, INPUT);
  pinMode(pressureSensor, INPUT);
  pinMode(oscillometricSensor, INPUT);
  pinMode(airPump, OUTPUT);
  pinMode(airValve, OUTPUT);
  
  digitalWrite(airPump, LOW);
  digitalWrite(airValve, LOW);
  
  Serial.println("=== Blood Pressure Monitor ===");
  Serial.println("Ready to collect data...");
  Serial.print("Conversion formula: mmHg = ");
  Serial.print(m, 2);
  Serial.print(" * V ");
  if(b >= 0) Serial.print("+ ");
  Serial.println(b, 2);
  Serial.println("\nPress button to start measurement...");
  Serial.println("==============================\n");
}

void loop() {
  int buttonPressed = digitalRead(pushButton);
  int pressure = analogRead(pressureSensor);
  
  switch(currentState) {
    case IDLE:
      if(buttonPressed == HIGH) {
        Serial.println("\n*** Starting Measurement ***");
        Serial.println("Inflating cuff...");
        currentState = INFLATING;
        sampleCount = 0;
        buttonPreviouslyReleased = false;
        beatCount = 0;
      }
      if (buttonPressed == LOW) {
        buttonPreviouslyReleased = true;
      }
      break;
      
    case INFLATING:
      pressure = analogRead(pressureSensor);
      
      if(pressure < TARGET_PRESSURE_ADC) {
        digitalWrite(airPump, HIGH);
        digitalWrite(airValve, HIGH);
        
        float voltage = (pressure * VREF) / ADC_MAX;
        float pressure_mmHg = m * voltage + b;
        Serial.print("Inflating... ADC: ");
        Serial.print(pressure);
        Serial.print(" | Pressure: ");
        Serial.print(pressure_mmHg, 1);
        Serial.println(" mmHg");
        
        delay(100);
      } else {
        digitalWrite(airPump, LOW);
        digitalWrite(airValve, LOW);
        
        float voltage = (pressure * VREF) / ADC_MAX;
        float pressure_mmHg = m * voltage + b;
        Serial.print("\nTarget pressure reached: ");
        Serial.print(pressure_mmHg, 1);
        Serial.println(" mmHg");
        Serial.println("Beginning measurement (deflating)...\n");
        
        delay(1000);
        currentState = MEASURING;
      }
      break;
      
    case MEASURING:
      if (sampleCount < MAX_SAMPLES) {
    pressure = analogRead(pressureSensor);
    int amplitude = measurePulseAmplitude();

    if (sampleCount >= SETTLING_SAMPLES) {
      // Save data only after the settling period
      pressureValues[sampleCount - SETTLING_SAMPLES] = pressure;
      amplitudeValues[sampleCount - SETTLING_SAMPLES] = amplitude;

      float voltage = (pressure * VREF) / ADC_MAX;
      float pressure_mmHg = m * voltage + b;

      Serial.print("Sample ");
      Serial.print(sampleCount - SETTLING_SAMPLES + 1);
      Serial.print(" | ADC: ");
      Serial.print(pressure);
      Serial.print(" | Voltage: ");
      Serial.print(voltage, 3);
      Serial.print(" V | Pressure: ");
      Serial.print(pressure_mmHg, 1);
      Serial.print(" mmHg | Amplitude: ");
      Serial.println(amplitude);
    } else {
      Serial.println("Skipping initial noisy sample...");
    }

    sampleCount++;
    delay(100);
  } else {
    currentState = COMPLETE;
  }
  break;
      
    case COMPLETE:
      digitalWrite(airPump, LOW);
      digitalWrite(airValve, HIGH); // Open valve to fully deflate
      
      calculateBloodPressure();
      calculateHeartRate();
      
      Serial.println("\nMeasurement complete.");
      Serial.println("Deflating cuff completely...");
      delay(3000);
      
      digitalWrite(airValve, LOW);
      Serial.println("Press button to measure again.\n");
      
      currentState = IDLE;
      break;
  }
}

int measurePulseAmplitude() {
  const int WINDOW_SIZE = 100;  
  int minVal = 1023;
  int maxVal = 0;
  
  for(int i = 0; i < WINDOW_SIZE; i++) {
    int reading = analogRead(oscillometricSensor);
    
    if(reading < minVal) minVal = reading;
    if(reading > maxVal) maxVal = reading;
    
    // Dynamic threshold
    int baseline = (maxVal + minVal) / 2;
    int dynamicThreshold = baseline + 10;

    // Peak detection
    if (reading > dynamicThreshold && millis() - lastBeatTime > 300) {
      Serial.print("Beat detected at ");
      Serial.print(millis());
      Serial.println(" ms");
      lastBeatTime = millis();
      if (beatCount < 20) {
        beatTimes[beatCount++] = lastBeatTime;
      }
    }

    delay(5);
  }
  return maxVal - minVal;
}

void calculateHeartRate() {
  if (beatCount < 2) {
    Serial.println("Not enough data to calculate heart rate");
    return;
  }

  unsigned long totalInterval = 0;
  for (int i = 1; i < beatCount; i++) {
    totalInterval += (beatTimes[i] - beatTimes[i - 1]);
  }

  float avgInterval = (float)totalInterval / (beatCount - 1);
  float bpm = 60000.0 / avgInterval;

  Serial.print("Heartbeat: ");
  Serial.print(bpm, 1);
  Serial.println(" BPM");
}

void calculateBloodPressure() {
  int maxAmplitude = 0;
  int mapPressure = 0;
  int mapIndex = 0;
  
  for(int i = 0; i < sampleCount; i++) {
    if(amplitudeValues[i] > maxAmplitude) {
      maxAmplitude = amplitudeValues[i];
      mapPressure = pressureValues[i];
      mapIndex = i;
    }
  }
  
  float mapVoltage = (mapPressure * VREF) / ADC_MAX;
  float mapMMHg = m * mapVoltage + b;

  int systolicTarget = maxAmplitude * 0.55;
  int systolicPressure = 0;
  int minDiff = 9999;
  
  for(int i = 0; i < mapIndex; i++) {
    int diff = abs(amplitudeValues[i] - systolicTarget);
    if(diff < minDiff) {
      minDiff = diff;
      systolicPressure = pressureValues[i];
    }
  }
  
  float systolicVoltage = (systolicPressure * VREF) / ADC_MAX;
  float systolicMMHg = m * systolicVoltage + b;
  
  int diastolicTarget = maxAmplitude * 0.75;
  int diastolicPressure = 0;
  minDiff = 9999;
  
  for(int i = mapIndex + 1; i < sampleCount; i++) {
    int diff = abs(amplitudeValues[i] - diastolicTarget);
    if(diff < minDiff) {
      minDiff = diff;
      diastolicPressure = pressureValues[i];
    }
  }
  
  float diastolicVoltage = (diastolicPressure * VREF) / ADC_MAX;
  float diastolicMMHg = m * diastolicVoltage + b;
  
  Serial.println("\n");
  Serial.println("================================");
  Serial.println("         FINAL RESULTS          ");
  Serial.println("================================");
  Serial.println("\nMean Arterial Pressure (MAP):");
  Serial.print("  Pressure: ");
  Serial.print(mapMMHg, 2);
  Serial.println(" mmHg");
  Serial.print("  Voltage: ");
  Serial.print(mapVoltage, 3);
  Serial.println(" V");
  Serial.print("  ADC: ");
  Serial.println(mapPressure);
  Serial.print("  Max Amplitude: ");
  Serial.println(maxAmplitude);
  Serial.print("  Sample Index: ");
  Serial.println(mapIndex + 1);
  
  Serial.println("\nSystolic Pressure (0.55 × max amplitude):");
  Serial.print("  Pressure: ");
  Serial.print(systolicMMHg, 2);
  Serial.println(" mmHg");
  Serial.print("  Voltage: ");
  Serial.print(systolicVoltage, 3);
  Serial.println(" V");
  Serial.print("  ADC: ");
  Serial.println(systolicPressure);
  
  Serial.println("\nDiastolic Pressure (0.75 × max amplitude):");
  Serial.print("  Pressure: ");
  Serial.print(diastolicMMHg, 2);
  Serial.println(" mmHg");
  Serial.print("  Voltage: ");
  Serial.print(diastolicVoltage, 3);
  Serial.println(" V");
  Serial.print("  ADC: ");
  Serial.println(diastolicPressure);
  
  Serial.println("\n--------------------------------");
  Serial.print("*** BLOOD PRESSURE: ");
  Serial.print((int)systolicMMHg);
  Serial.print("/");
  Serial.print((int)diastolicMMHg);
  Serial.println(" mmHg ***");
  Serial.println("================================");
}

float DHg(int adcValue) {
  float voltage = (adcValue * VREF) / ADC_MAX;
  return m * voltage + b;
}

float adcToVoltage(int adcValue) {
  return (adcValue * VREF) / ADC_MAX;
}
