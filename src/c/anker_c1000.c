#include "anker_c1000.h"
#include "anker_tlv.h"
#include <stdio.h>
#include <string.h>

static void copy_tlv_str(char *dst, size_t cap, const anker_tlv_item_t *it) {
  if (!dst || cap == 0) {
    return;
  }
  const uint8_t *p = it->val;
  size_t n = it->val_len;
  if (!p || n == 0) {
    dst[0] = 0;
    return;
  }
  size_t m = 0;
  while (m < n && m + 1 < cap && p[m] != 0) {
    dst[m] = (char)p[m];
    m++;
  }
  dst[m] = 0;
}

static bool tlv_num(const anker_tlv_item_t *it, uint32_t *out) {
  if (it->type == ANKER_TLV_U8 || it->type == ANKER_TLV_U16 || it->type == ANKER_TLV_U32) {
    *out = it->uval;
    return true;
  }
  if (it->raw && it->raw_len >= 2) {
    const uint8_t *p = it->raw + 1;
    size_t n = (size_t)(it->raw_len - 1);
    if (n == 1) {
      *out = p[0];
      return true;
    }
    if (n == 2) {
      *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8);
      return true;
    }
    if (n == 4) {
      *out = (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
             ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
      return true;
    }
  }
  return false;
}

int anker_c1000_decode_telemetry(const uint8_t *body, size_t len,
                                 uint16_t opcode, uint32_t now_s,
                                 anker_c1000_state_t *st) {
  if (!body || !st || len < 2) {
    return 0;
  }
  const uint8_t *p = body;
  size_t left = len;
  anker_tlv_item_t it;
  int count = 0;

  while (anker_tlv_next(&p, &left, &it) == 1) {
    count++;
    uint32_t v = 0;
    bool has_num = tlv_num(&it, &v);

    switch (it.tag) {
      case 0xA2: if (has_num) st->ac_countdown_s = v; break;
      case 0xA3: if (has_num) st->car_countdown_s = v; break;
      case 0xA4: if (has_num) st->remaining_tenths_h = (uint16_t)v; break;
      case 0xA5: if (has_num) st->ac_input_w = (uint16_t)v; break;
      case 0xA6: if (has_num) st->ac_output_w = (uint16_t)v; break;
      case 0xA7: if (has_num) st->pd1_output_w = (uint16_t)v; break;
      case 0xA8: if (has_num) st->pd2_output_w = (uint16_t)v; break;
      case 0xA9: if (has_num) st->usb1_output_w = (uint16_t)v; break;
      case 0xAA: if (has_num) st->usb2_output_w = (uint16_t)v; break;
      case 0xAB: if (has_num) st->usb3_output_w = (uint16_t)v; break;
      case 0xAC: if (has_num) st->usb4_output_w = (uint16_t)v; break;
      case 0xAD: if (has_num) st->car1_output_w = (uint16_t)v; break;
      case 0xAE: if (has_num) st->solar_input_w = (uint16_t)v; break;
      case 0xAF: if (has_num) st->total_input_w = (uint16_t)v; break;
      case 0xB0: if (has_num) st->total_output_w = (uint16_t)v; break;
      case 0xB2: if (has_num) st->ac_cable_plugged = (v != 0); break;
      case 0xB5: if (has_num) st->inverter_fw = (uint16_t)v; break;
      case 0xB9: if (has_num) st->sub_package_version = (uint16_t)v; break;
      case 0xBA: if (has_num) st->firmware_version = (uint16_t)v; break;
      case 0xBB:
        if (has_num && opcode == 0x0402) {
          st->ac_output_enabled = (v != 0);
        }
        break;
      case 0xBC: if (has_num) st->charge_source_state = (uint8_t)v; break;
      case 0xBD: if (has_num) st->bms_temp_major_c = (int16_t)(int8_t)(v & 0xFF); break;
      case 0xBE: if (has_num) st->bms_temp_minor_c = (int16_t)(int8_t)(v & 0xFF); break;
      case 0xBF: if (has_num) st->bms_state_major = (uint8_t)v; break;
      case 0xC0: if (has_num) st->bms_state_minor = (uint8_t)v; break;
      case 0xC1: if (has_num) st->battery_pct = (uint8_t)(v > 100 ? 100 : v); break;
      case 0xC2: if (has_num) st->battery_pct_minor = (uint8_t)(v > 100 ? 100 : v); break;
      case 0xC5: if (has_num) st->sub_battery_present = (v != 0); break;
      case 0xC6: if (has_num) st->pd1_work_state = (uint8_t)v; break;
      case 0xC7: if (has_num) st->pd2_work_state = (uint8_t)v; break;
      case 0xC8: if (has_num) st->usb1_work_state = (uint8_t)v; break;
      case 0xC9: if (has_num) st->usb2_work_state = (uint8_t)v; break;
      case 0xCA: if (has_num) st->usb3_work_state = (uint8_t)v; break;
      case 0xCB: if (has_num) st->usb4_work_state = (uint8_t)v; break;
      case 0xCC:
        if (has_num) {
          st->car1_work_state = (uint8_t)v;
          if (opcode == 0x0402) {
            st->car_output_enabled = (v != 0);
          }
        }
        break;
      case 0xCD: if (has_num) st->fault_minor = (uint16_t)v; break;
      case 0xCE: if (has_num) st->device_error_code = (uint16_t)v; break;
      case 0xCF: if (has_num) st->fault_major = (uint16_t)v; break;
      case 0xD0: copy_tlv_str(st->serial_number, sizeof(st->serial_number), &it); break;
      case 0xD1: if (has_num) { st->ac_charge_limit_w = (uint16_t)v; st->have_settings = true; } break;
      case 0xD2: if (has_num) st->device_timeout_min = (uint16_t)v; break;
      case 0xD3: if (has_num) st->screen_timeout_s = (uint16_t)v; break;
      case 0xD4: if (has_num) st->inverter_wait_time = (uint16_t)v; break;
      case 0xD5: copy_tlv_str(st->work_limits_major, sizeof(st->work_limits_major), &it); break;
      case 0xD6: copy_tlv_str(st->work_limits_minor, sizeof(st->work_limits_minor), &it); break;
      case 0xD7: if (has_num) { st->ac_output_enabled = (v != 0); st->have_settings = true; } break;
      case 0xD8: if (has_num) st->car_output_enabled = (v != 0); break;
      case 0xD9: if (has_num) st->lcd_brightness = (uint8_t)v; break;
      case 0xDA: if (has_num) st->ac_frequency_hz = (uint16_t)v; break;
      case 0xDB: if (has_num) st->power_saving_mode = (uint8_t)v; break;
      case 0xDC: if (has_num) st->ambient_light = (uint8_t)v; break;
      case 0xDD: if (has_num) st->temp_unit = (uint8_t)v; break;
      case 0xDE: if (has_num) st->screen_enabled = (v != 0); break;
      case 0xE5: if (has_num) st->ultra_fast_charging = (v != 0); break;
      case 0xF7: if (has_num) st->output_port_memory = ((v & 1u) != 0); break;
      case 0xF8:
        if (it.raw && it.raw_len >= 3) {
          const uint8_t *b = it.raw + 1;
          st->car_power_saving = (b[0] == 2);
          st->smart_ac_output = (b[1] == 2);
        }
        break;
      case 0xF9: if (has_num) st->voltage_type = (uint8_t)v; break;
      default:
        break;
    }
  }

  if (count > 0) {
    st->valid = true;
    st->report_count++;
    st->last_update_s = now_s;
  }
  return count;
}

int anker_c1000_build_poll(uint32_t epoch, uint8_t *out, size_t cap) {
  static const uint8_t sel = 0x21;
  int off = anker_tlv_put_bare(out, cap, 0, 0xA1, &sel, 1);
  if (off < 0) {
    return -1;
  }
  return anker_tlv_put_u32(out, cap, (size_t)off, 0xFE, epoch);
}

int anker_c1000_build_setter(uint8_t width, uint32_t value, uint32_t epoch,
                             uint8_t *out, size_t cap) {
  static const uint8_t sel = 0x21;
  int off = anker_tlv_put_bare(out, cap, 0, 0xA1, &sel, 1);
  if (off < 0) {
    return -1;
  }
  if (width == 1) {
    off = anker_tlv_put_u8(out, cap, (size_t)off, 0xA2, (uint8_t)value);
  } else if (width == 2) {
    off = anker_tlv_put_u16(out, cap, (size_t)off, 0xA2, (uint16_t)value);
  } else if (width == 4) {
    off = anker_tlv_put_u32(out, cap, (size_t)off, 0xA2, value);
  } else {
    return -1;
  }
  if (off < 0) {
    return -1;
  }
  return anker_tlv_put_u32(out, cap, (size_t)off, 0xFE, epoch);
}

const char *anker_bms_state_str(uint8_t s) {
  switch (s) {
    case 0: return "Idle";
    case 1: return "Discharging";
    case 2: return "Charging";
    default: return "Unknown";
  }
}

const char *anker_charge_src_str(uint8_t s) {
  switch (s) {
    case 0: return "None";
    case 1: return "DC / Solar";
    case 2: return "AC Grid";
    case 3: return "AC + Solar";
    default: return "Other";
  }
}

const char *anker_port_state_str(uint8_t s, uint16_t watts) {
  if (watts > 0) {
    return "Active";
  }
  switch (s) {
    case 0: return "Idle";
    case 1: return "Active";
    case 2: return "Protected";
    default: return "Ready";
  }
}

const char *anker_ambient_str(uint8_t s) {
  switch (s) {
    case 0: return "Off";
    case 1: return "Low";
    case 2: return "Mid";
    case 3: return "High";
    case 4: return "SOS";
    default: return "?";
  }
}

const char *anker_brightness_str(uint8_t s) {
  switch (s) {
    case 1: return "Low";
    case 2:
    case 0x80: return "Mid";
    case 3: return "High";
    default: return "?";
  }
}

void anker_format_remaining(uint16_t tenths_h, char *buf, size_t cap) {
  if (tenths_h == 0) {
    snprintf(buf, cap, "--");
    return;
  }
  uint32_t total_min = (uint32_t)tenths_h * 6u;
  uint32_t days = total_min / (24u * 60u);
  uint32_t hrs = (total_min / 60u) % 24u;
  uint32_t mins = total_min % 60u;
  if (days > 0) {
    snprintf(buf, cap, "%ud %uh", (unsigned)days, (unsigned)hrs);
  } else if (hrs > 0) {
    snprintf(buf, cap, "%uh %02um", (unsigned)hrs, (unsigned)mins);
  } else {
    snprintf(buf, cap, "%um", (unsigned)mins);
  }
}

void anker_format_temp(int16_t temp_c, uint8_t unit_pref, uint8_t dev_unit, char *buf, size_t cap) {
  bool use_f = (unit_pref == 2) || (unit_pref == 0 && dev_unit == 1);
  if (use_f) {
    int f = (temp_c * 9 + (temp_c >= 0 ? 2 : -2)) / 5 + 32;
    snprintf(buf, cap, "%dF", f);
  } else {
    snprintf(buf, cap, "%dC", (int)temp_c);
  }
}

void anker_format_timer(uint32_t sec, char *buf, size_t cap) {
  if (sec == 0) {
    snprintf(buf, cap, "Off");
    return;
  }
  uint32_t h = sec / 3600u;
  uint32_t m = (sec % 3600u) / 60u;
  uint32_t s = sec % 60u;
  if (h > 0) {
    snprintf(buf, cap, "%uh %02um", (unsigned)h, (unsigned)m);
  } else if (m > 0) {
    snprintf(buf, cap, "%um %02us", (unsigned)m, (unsigned)s);
  } else {
    snprintf(buf, cap, "%us", (unsigned)s);
  }
}
