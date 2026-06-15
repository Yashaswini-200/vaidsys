#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <math.h>

const char* WIFI_SSID     = "ZTE-pxD6YP";
const char* WIFI_PASSWORD = "p6pdrtap";

String API_KEY = "VMI8Y3FS5405GOYO";

const char* THINGSPEAK_SERVER = "http://api.thingspeak.com/update";


enum TempState
{
  TEMP_NORMAL,
  TEMP_HEATING,
  TEMP_FAULT,
  TEMP_RECOVERY
};

enum FaultState
{
  FAULT_NORMAL,
  FAULT_WARNING,
  FAULT_CRITICAL,
  FAULT_RECOVERY
};

TempState currentTempState = TEMP_NORMAL;
unsigned long tempStateStart = 0;

float temperature = 37.0f;


#define RMS_BUFFER_SIZE 10

float rmsBuffer[RMS_BUFFER_SIZE];
int rmsIndex = 0;
int rmsCount = 0;

FaultState currentFaultState = FAULT_NORMAL;
int healthyCount = 0;
unsigned long lastUploadTime = 0;
const unsigned long UPLOAD_INTERVAL = 15000;

float generateVibration()
{
  static float t = 0.0f;

  float noise =
      (((float)rand() / RAND_MAX) - 0.5f) * 0.4f;

  float amplitude = 1.0f;

  switch (currentTempState)
  {
    case TEMP_NORMAL:
      amplitude = 1.0f;
      break;

    case TEMP_HEATING:
      amplitude = 1.5f;
      break;

    case TEMP_FAULT:
      amplitude = 3.0f;
      break;

    case TEMP_RECOVERY:
      amplitude = 1.2f;
      break;
  }

  float vibration =
      amplitude * sin(t) + noise;

  t += 0.2f;

  return vibration;
}


void updateTempStateMachine()
{
  unsigned long elapsed =
      millis() - tempStateStart;

  switch (currentTempState)
  {
    case TEMP_NORMAL:

      if (elapsed > 15000)
      {
        currentTempState = TEMP_HEATING;
        tempStateStart = millis();
      }
      break;

    case TEMP_HEATING:

      if (elapsed > 10000)
      {
        currentTempState = TEMP_FAULT;
        tempStateStart = millis();
      }
      break;

    case TEMP_FAULT:

      if (elapsed > 10000)
      {
        currentTempState = TEMP_RECOVERY;
        tempStateStart = millis();
      }
      break;

    case TEMP_RECOVERY:

      if (elapsed > 10000)
      {
        currentTempState = TEMP_NORMAL;
        tempStateStart = millis();
      }
      break;
  }
}

float generateTemperature()
{
  updateTempStateMachine();

  float target = 37.0f;

  switch (currentTempState)
  {
    case TEMP_NORMAL:
      target = 37.0f;
      break;

    case TEMP_HEATING:
      target = 48.0f;
      break;

    case TEMP_FAULT:
      target = 60.0f;
      break;

    case TEMP_RECOVERY:
      target = 37.0f;
      break;
  }

  float fluctuation =
      (((float)rand() / RAND_MAX) - 0.5f) * 0.4f;

  temperature += fluctuation;
  temperature += 0.05f * (target - temperature);

  return temperature;
}


void addSample(float sample)
{
  rmsBuffer[rmsIndex] = sample;

  rmsIndex =
      (rmsIndex + 1) % RMS_BUFFER_SIZE;

  if (rmsCount < RMS_BUFFER_SIZE)
  {
    rmsCount++;
  }
}

bool isRmsReady()
{
  return rmsCount >= RMS_BUFFER_SIZE;
}

float getRms()
{
  float sum = 0.0f;

  for (int i = 0; i < RMS_BUFFER_SIZE; i++)
  {
    sum += rmsBuffer[i] * rmsBuffer[i];
  }

  return sqrt(sum / RMS_BUFFER_SIZE);
}

FaultState getFaultState(
    float temperature,
    float rms)
{
  bool healthy =
      (temperature <= 40.0f &&
       rms <= 1.2f);

  bool warning =
      ((temperature > 40.0f &&
        temperature <= 50.0f) ||

       (rms > 1.2f &&
        rms <= 1.5f) ||

       (temperature > 50.0f &&
        rms <= 1.2f) ||

       (temperature <= 40.0f &&
        rms > 1.5f));

  bool critical =
      (temperature > 50.0f &&
       rms > 1.5f);

  switch (currentFaultState)
  {
    case FAULT_CRITICAL:

      if (healthy)
      {
        currentFaultState =
            FAULT_RECOVERY;

        healthyCount = 0;
      }
      else if (warning)
      {
        currentFaultState =
            FAULT_WARNING;
      }
      break;

    case FAULT_RECOVERY:

      if (healthy)
      {
        healthyCount++;

        if (healthyCount >= 10)
        {
          currentFaultState =
              FAULT_NORMAL;

          healthyCount = 0;
        }
      }
      else
      {
        if (critical)
        {
          currentFaultState =
              FAULT_CRITICAL;
        }
        else if (warning)
        {
          currentFaultState =
              FAULT_WARNING;
        }

        healthyCount = 0;
      }
      break;

    case FAULT_NORMAL:

      if (critical)
      {
        currentFaultState =
            FAULT_CRITICAL;
      }
      else if (warning)
      {
        currentFaultState =
            FAULT_WARNING;
      }
      break;

    case FAULT_WARNING:

      if (healthy)
      {
        currentFaultState =
            FAULT_NORMAL;
      }
      else if (critical)
      {
        currentFaultState =
            FAULT_CRITICAL;
      }
      break;
  }

  return currentFaultState;
}


void uploadToThingSpeak(
    float temperature,
    float rms,
    float vibration,
    FaultState state)
{
    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("WiFi Disconnected");
        return;
    }

    String stateText;

    switch (state)
    {
        case FAULT_NORMAL:
            stateText = "NORMAL";
            break;

        case FAULT_WARNING:
            stateText = "WARNING";
            break;

        case FAULT_CRITICAL:
            stateText = "CRITICAL";
            break;

        case FAULT_RECOVERY:
            stateText = "RECOVERY";
            break;

        default:
            stateText = "UNKNOWN";
            break;
    }

    WiFiClient client;
    HTTPClient http;

    String url =
        String(THINGSPEAK_SERVER) +
        "?api_key=" + API_KEY +
        "&field1=" + String(temperature, 2) +
        "&field2=" + String(rms, 3) +
        "&field3=" + String((int)state) +
        "&field4=" + String(vibration, 3) +
        "&status=" + stateText;

    Serial.println("\nUploading to ThingSpeak...");
    Serial.println(url);

    http.begin(client, url);

    int httpCode = http.GET();

    Serial.print("HTTP Response Code: ");
    Serial.println(httpCode);

    if (httpCode > 0)
    {
        String payload = http.getString();

        Serial.print("Entry ID: ");
        Serial.println(payload);
    }
    else
    {
        Serial.print("Upload Failed: ");
        Serial.println(http.errorToString(httpCode));
    }

    http.end();
}
void setup()
{
  Serial.begin(115200);

  randomSeed(analogRead(A0));

  WiFi.begin(
      WIFI_SSID,
      WIFI_PASSWORD);

  Serial.print("Connecting");

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi Connected");
  Serial.println(WiFi.localIP());

  tempStateStart = millis();
}


void loop()
{
  float vibration =
      generateVibration();

  float temperature =
      generateTemperature();

  addSample(vibration);

  if (!isRmsReady())
  {
    delay(100);
    return;
  }

  float rms = getRms();

  FaultState state =
      getFaultState(
          temperature,
          rms);

  Serial.print("Temp: ");
  Serial.print(temperature);

  Serial.print(" RMS: ");
  Serial.print(rms);

  Serial.print(" Vib: ");
  Serial.print(vibration);

  Serial.print(" State: ");
  Serial.println((int)state);

  if (millis() - lastUploadTime >=
      UPLOAD_INTERVAL)
  {
    lastUploadTime = millis();

    uploadToThingSpeak(
        temperature,
        rms,
        vibration,
        state);
  }

  delay(100);
}
