#include "wled.h"

#ifdef WLED_ENABLE_DMX_INPUT

#ifdef ESP8266
#error DMX input is only supported on ESP32
#endif

#include "dmx_input.h"
#include <rdm/responder.h>
#include <dmx/sniffer.h>

void rdmPersonalityChangedCb(dmx_port_t dmxPort, const rdm_header_t *header,
                             void *context)
{
  DMXInput *dmx = static_cast<DMXInput *>(context);

  if (!dmx) {
    DEBUG_PRINTLN("DMX: Error: no context in rdmPersonalityChangedCb");
    return;
  }

  if (header->cc == RDM_CC_SET_COMMAND_RESPONSE) {
    const uint8_t personality = dmx_get_current_personality(dmx->inputPortNum);
    DMXMode = std::min(DMX_MODE_PRESET, std::max(DMX_MODE_SINGLE_RGB, int(personality)));
    configNeedsWrite = true;
    DEBUG_PRINTF("DMX personality changed to to: %d\n", DMXMode);
  }
}

void rdmAddressChangedCb(dmx_port_t dmxPort, const rdm_header_t *header,
                         void *context)
{
  DMXInput *dmx = static_cast<DMXInput *>(context);

  if (!dmx) {
    DEBUG_PRINTLN("DMX: Error: no context in rdmAddressChangedCb");
    return;
  }

  if (header->cc == RDM_CC_SET_COMMAND_RESPONSE) {
    const uint16_t addr = dmx_get_start_address(dmx->inputPortNum);
    DMXAddress = std::min(512, int(addr));
    configNeedsWrite = true;
    DEBUG_PRINTF("DMX start addr changed to: %d\n", DMXAddress);
  }
}

static dmx_config_t createConfig()
{
  dmx_config_t config = {};
  config.pd_size = 0;
  config.dmx_start_address = DMXAddress;
  config.model_id = 0;
  config.product_category = RDM_PRODUCT_CATEGORY_FIXTURE;
  config.software_version_id = VERSION;
  strcpy(config.device_label, "WLED_MM");

  const std::string dmxWledVersionString = "WLED_V" + std::to_string(VERSION);
  strncpy(config.software_version_label, dmxWledVersionString.c_str(), 32);
  config.software_version_label[32] = '\0'; // zero termination in case versionString string was longer than 32 chars

  config.personalities[0].description = "SINGLE_RGB";
  config.personalities[0].footprint = 3;
  config.personalities[1].description = "SINGLE_DRGB";
  config.personalities[1].footprint = 4;
  config.personalities[2].description = "EFFECT";
  config.personalities[2].footprint = 15;
  config.personalities[3].description = "MULTIPLE_RGB";
  config.personalities[3].footprint = std::min(512, int(strip.getLengthTotal()) * 3);
  config.personalities[4].description = "MULTIPLE_DRGB";
  config.personalities[4].footprint = std::min(512, int(strip.getLengthTotal()) * 3 + 1);
  config.personalities[5].description = "MULTIPLE_RGBW";
  config.personalities[5].footprint = std::min(512, int(strip.getLengthTotal()) * 4);
  config.personalities[6].description = "EFFECT_W";
  config.personalities[6].footprint = 18;
  config.personalities[7].description = "EFFECT_SEGMENT";
  config.personalities[7].footprint = std::min(512, strip.getSegmentsNum() * 15);
  config.personalities[8].description = "EFFECT_SEGMENT_W";
  config.personalities[8].footprint = std::min(512, strip.getSegmentsNum() * 18);
  config.personalities[9].description = "PRESET";
  config.personalities[9].footprint = 1;

  config.personality_count = 10;
  // rdm personalities are numbered from 1, thus we can just set the DMXMode directly.
  config.current_personality = DMXMode;

  return config;
}

void dmxReceiverTask(void *context)
{
  DMXInput *instance = static_cast<DMXInput *>(context);
  if (instance == nullptr) {
    return;
  }

  if (instance->installDriver()) {
    while (true) {
      instance->updateInternal();
      vTaskDelay(1);
    }
  }
}

bool DMXInput::installDriver()
{

  const auto config = createConfig();
  DEBUG_PRINTF("DMX port: %u\n", inputPortNum);
  if (!dmx_driver_install(inputPortNum, &config, DMX_INTR_FLAGS_DEFAULT)) {
    DEBUG_PRINTF("Error: Failed to install dmx driver\n");
    return false;
  }

  DEBUG_PRINTF("Listening for DMX on pin %u\n", rxPin);
  if (txPin != 255) {
    DEBUG_PRINTF("DMX input using UART TX pin %u for port routing only\n", txPin);
  } else {
    DEBUG_PRINTF("DMX input running in RX-only mode\n");
  }
  bool dmx_set_pin_result = dmx_set_pin(inputPortNum,
                                        (txPin != 255) ? txPin : DMX_PIN_NO_CHANGE,
                                        rxPin,
                                        DMX_PIN_NO_CHANGE);
  DEBUG_PRINTF("DMX set pin result: %s\n", dmx_set_pin_result ? "true" : "false");
  esp_err_t gpio_isr_result = gpio_install_isr_service(0);
  if (gpio_isr_result == ESP_OK) {
    DEBUG_PRINTLN("DMX GPIO ISR service installed");
  } else if (gpio_isr_result == ESP_ERR_INVALID_STATE) {
    DEBUG_PRINTLN("DMX GPIO ISR service already installed");
  } else {
    DEBUG_PRINTF("DMX GPIO ISR service install failed: %d\n", gpio_isr_result);
  }
  bool dmx_sniffer_result = dmx_sniffer_enable(inputPortNum, rxPin);
  DEBUG_PRINTF("DMX sniffer enable result: %s\n", dmx_sniffer_result ? "true" : "false");

  /*bool rdm_register_dmx_start_address_result = rdm_register_dmx_start_address(inputPortNum, rdmAddressChangedCb, this);
  DEBUG_PRINTF("RDM register DMX start address result: %s\n", rdm_register_dmx_start_address_result ? "true" : "false");
  bool rdm_register_dmx_personality_result = rdm_register_dmx_personality(inputPortNum, rdmPersonalityChangedCb, this);
  DEBUG_PRINTF("RDM register DMX personality result: %s\n", rdm_register_dmx_personality_result ? "true" : "false");
  rdmIdentifySupported = rdm_register_identify_device(inputPortNum, nullptr, this);
  DEBUG_PRINTF("RDM register identify result: %s\n", rdmIdentifySupported ? "true" : "false");
  */
  initialized = true;
  return true;
}

void DMXInput::init(uint8_t rxPin, uint8_t txPin, uint8_t enPin, uint8_t inputPortNum)
{

#ifdef WLED_ENABLE_DMX_OUTPUT
  //TODO add again once dmx output has been merged
  // if(inputPortNum == dmxOutputPort)
  // {
  //   DEBUG_PRINTF("DMXInput: Error: Input port == output port");
  //   return;
  // }
#endif

  if (inputPortNum <= (SOC_UART_NUM - 1) && inputPortNum > 0) {
    this->inputPortNum = inputPortNum;
  }
  else {
    DEBUG_PRINTF("DMXInput: Error: invalid inputPortNum: %d\n", inputPortNum);
    return;
  }

  if (rxPin > 0) {
  
    const managed_pin_type pins[] = {
        {(int8_t)rxPin, false}};
    const bool pinsAllocated = PinManager::allocateMultiplePins(pins, 1, PinOwner::DMX_INPUT);
    if (!pinsAllocated) {
      DEBUG_PRINTF("DMXInput: Error: Failed to allocate RX pin for DMX_INPUT. Pin already in use:\n");
      DEBUG_PRINTF("rx in use by: %s\n", PinManager::getPinOwner(rxPin));
      return;
      }else {
        DEBUG_PRINTF("DMXInput: Successfully allocated RX pin for DMX_INPUT rx: %u\n", rxPin); 
      }
  
      this->rxPin = rxPin;
      this->txPin = txPin;
      this->enPin = 255;

      // esp_dmx reception on classic ESP32 appears to be more reliable on core 0.
      xTaskCreatePinnedToCore(dmxReceiverTask, "DMX_RCV_TASK", 10240, this, 1, &task, 0);
      if (!task) {
        DEBUG_PRINTF("Error: Failed to create dmx rcv task");
      }else {
        DEBUG_PRINTF("DMXInput: Successfully created DMX receive task on core 0 with handle %p\n", task);
      }
  }
  else {
    DEBUG_PRINTLN("DMX input disabled due to rxPin not set");
    return;
  }
}

void DMXInput::updateInternal()
{
  if (!initialized) {
    return;
  }

  static int overflow_count = 0;
  static int packet_count = 0;
  static int timeout_count = 0;

  checkAndUpdateConfig();

  dmx_packet_t packet;
  unsigned long receive_start = millis();
  
  // Debug: Log receive attempts occasionally
  static int receive_attempts = 0;
  receive_attempts++;
  if (receive_attempts % 100 == 0) {
    DEBUG_PRINTF("DMX: receive attempt #%d, connected=%d\n", receive_attempts, (int)connected.load());
  }
  
  if (dmx_receive(inputPortNum, &packet, DMX_TIMEOUT_TICK)) {
    unsigned long receive_time = millis() - receive_start;
    packet_count++;
    timeout_count = 0;  // Reset timeout counter on successful receive
    
    if (packet_count <= 5 || packet_count % 200 == 0) {
      DEBUG_PRINTF("DMX: Received packet! err=%d, size=%u, sc=%d, time=%lu ms\n",
                   packet.err, unsigned(packet.size), packet.sc, receive_time);
    }
    
    // Warn if packet is incomplete (less than typical DMX)
    if (packet.size < 10) {
      DEBUG_PRINTF("DMX WARNING: Very small packet (%d bytes) - may be incomplete!\n", packet.size);
    }
    
    // Read DMX data regardless of UART_OVERFLOW (data may still be valid)
    if (!packet.is_rdm && packet.size > 0) {
      const std::lock_guard<std::mutex> lock(dmxDataLock);
      const size_t readSize = std::min(packet.size, sizeof(dmxdata));
      memset(dmxdata, 0, sizeof(dmxdata));
      dmx_read(inputPortNum, dmxdata, readSize);
      
      // Log channel data without the start code, since DMX slot 0 is always the SC.
      if (packet_count <= 5) {  // Only log first 5 packets
        const size_t firstSlot = (readSize > 1) ? 1 : 0;
        const size_t slotCount = (readSize > 1) ? std::min(readSize - 1, size_t(4)) : std::min(readSize, size_t(4));
        DEBUG_PRINTF("DMX data first %u slots%s: [",
                     unsigned(slotCount),
                     (readSize > 1) ? " (excluding start code)" : "");
        for (size_t i = 0; i < slotCount; i++) {
          if (i > 0) DEBUG_PRINTF(",");
          DEBUG_PRINTF("%d", dmxdata[firstSlot + i]);
        }
        DEBUG_PRINTF("]\n");
      }
    }
    
    // Handle error conditions
    if (!packet.err) {
      // No error - normal operation
      if(!connected) {
        DEBUG_PRINTLN("DMX Input - connected");
      }
      connected = true;
        identify = rdmIdentifySupported && isIdentifyOn();
      }
    else if (packet.err == DMX_ERR_UART_OVERFLOW) {
      // UART overflow is tolerable - data may be valid, keep connected
      overflow_count++;
      if(!connected) {
        DEBUG_PRINTLN("DMX Input - connected (with overflow tolerance)");
      }
      connected = true;
      DEBUG_PRINTF("DMX packet overflow tolerated: size: %d, sc: %d, is_rdm: %d, total_packets: %d, overflows: %d, receive_time: %lu ms\n", 
                   packet.size, packet.sc, packet.is_rdm, packet_count, overflow_count, receive_time);
    }
    else {
      // Critical errors - disconnect
      const char* errStr;
      switch (packet.err) {
        case DMX_OK: errStr = "DMX_OK"; break;
        case DMX_ERR_TIMEOUT: errStr = "DMX_ERR_TIMEOUT"; break;
        case DMX_ERR_UART_OVERFLOW: errStr = "DMX_ERR_UART_OVERFLOW"; break;
        case DMX_ERR_IMPROPER_SLOT: errStr = "DMX_ERR_IMPROPER_SLOT"; break;
        case DMX_FAIL: errStr = "DMX_FAIL"; break;
        default: errStr = "UNKNOWN"; break;
      }
      DEBUG_PRINTF("DMX packet critical error: %s (%d), size: %d, sc: %d, is_rdm: %d, total_packets: %d, receive_time: %lu ms\n", 
                   errStr, packet.err, packet.size, packet.sc, packet.is_rdm, packet_count, receive_time);
      if(connected) {
        DEBUG_PRINTLN("DMX Input - disconnected");
      }
      connected = false;
    }
  }
  else {
    // dmx_receive() returned false - likely timeout (no signal on UART)
    // Timeouts between packets are normal - don't disconnect immediately
    timeout_count++;
    dmx_metadata_t metadata;
    if (dmx_sniffer_get_data(inputPortNum, &metadata, 0)) {
      DEBUG_PRINTF("DMX sniffer: break=%lu us, mab=%lu us\n",
                   (unsigned long)metadata.break_len,
                   (unsigned long)metadata.mab_len);
    }
      
    // Only disconnect after many consecutive timeouts (means no packets received)
    if (timeout_count > 10) {
      if(connected) {
        DEBUG_PRINTLN("DMX Input - disconnected (too many timeouts - no signal)");
      }
      connected = false;
    }
    
    if (timeout_count % 2 == 0) {  // Log every 2 timeouts to avoid flood
      DEBUG_PRINTF("DMX: Timeout waiting for packet - timeout_count: %d\n", timeout_count);
    }
  }
}


void DMXInput::update()
{
  static int update_count = 0;
  update_count++;
  
  // Debug: Log update calls occasionally
  if (update_count % 500 == 0) {
    bool conn = connected.load();
    bool ident = identify.load();
    DEBUG_PRINTF("DMX: update() called, connected=%d, identify=%d, update_count=%d\n", conn, ident, update_count);
  }
  
  if (identify.load()) {
    DEBUG_PRINTLN("DMX: Executing identify (all LEDs on)");
    turnOnAllLeds();
  }
  else if (connected.load()) {
    const std::lock_guard<std::mutex> lock(dmxDataLock);
    handleDMXData(1, 512, dmxdata, REALTIME_MODE_DMX, 0);
  }
}

void DMXInput::turnOnAllLeds()
{
  // TODO not sure if this is the correct way?
  const uint16_t numPixels = strip.getLengthTotal();
  for (uint16_t i = 0; i < numPixels; ++i)
  {
    strip.setPixelColor(i, 255, 255, 255, 255);
  }
  strip.setBrightness(255, true);
  strip.show();
}

void DMXInput::disable()
{
  if (initialized) {
    dmx_driver_disable(inputPortNum);
  }
}
void DMXInput::enable()
{
  if (initialized) {
    dmx_driver_enable(inputPortNum);
  }
}

bool DMXInput::isIdentifyOn() const
{
  if (!rdmIdentifySupported) {
    return false;
  }

  uint8_t identify = 0;
  const bool gotIdentify = rdm_get_identify_device(inputPortNum, &identify);
  // gotIdentify should never be false because it is a default parameter in rdm
  // but just in case we check for it anyway
  return bool(identify) && gotIdentify;
}

void DMXInput::checkAndUpdateConfig()
{

  /**
   * The global configuration variables are modified by the web interface.
   * If they differ from the driver configuration, we have to update the driver
   * configuration.
   */

  const uint8_t currentPersonality = dmx_get_current_personality(inputPortNum);
  if (currentPersonality != DMXMode) {
    DEBUG_PRINTF("DMX personality has changed from %d to %d\n", currentPersonality, DMXMode);
    dmx_set_current_personality(inputPortNum, DMXMode);
  }

  const uint16_t currentAddr = dmx_get_start_address(inputPortNum);
  if (currentAddr != DMXAddress) {
    DEBUG_PRINTF("DMX address has changed from %d to %d\n", currentAddr, DMXAddress);
    dmx_set_start_address(inputPortNum, DMXAddress);
  }
}

#endif
