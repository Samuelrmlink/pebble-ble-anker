/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pebble.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup BLECentral Bluetooth accessories
//!   \brief Talking to a Bluetooth LE accessory straight from the watch, without the phone.
//!
//! The watch scans for accessories, connects to one of them alongside the phone, and reads, writes
//! and subscribes to its GATT characteristics, or exchanges messages of up to
//! \ref BLE_CENTRAL_MESSAGE_MAX_LENGTH bytes with it.
//!
//! Call \ref ble_central_open first. One app or background worker at a time has the API open, and
//! everything it started ends when it calls \ref ble_central_close, exits or crashes. There is one
//! scan and one connection at a time on the whole watch, and the watch cannot scan while it tries
//! to connect. Either may be in use by the system, in which case it is \ref BLECentralStatusBusy.
//! What is asked for while a connection of an earlier use of the API still ends starts once it
//! ended: within a few seconds, if the accessory went silent.
//!
//! Nothing blocks: each call that returns \ref BLECentralStatusOk is followed by an event, given to
//! the handler of its kind on the app's or worker's own event loop. Any function of the API may be
//! called from a handler.
//!
//! The system decides how the radio is used: how often it listens, how fast a connection goes, and
//! that a connection with nothing going over it for a while is ended. The time an app may spend
//! scanning and trying to connect comes out of a budget that refills slowly; see
//! \ref ble_central_get_budget.
//!
//! To wait for an accessory for long, a background worker gives the system what its beacon looks
//! like with \ref ble_central_watch_start, and sleeps until it is near.
//!
//! An app can always open the API while its own worker has it: the worker loses it, as if it had
//! called \ref ble_central_close, and \ref BLECentralHandlers.session_taken is called there.
//! \ref BLECentralHandlers.session_free tells the worker when it can open the API again. A worker
//! never takes it from its app, and nobody takes it from another app or its worker.
//!
//! The user has to let an app use the API. The watch asks them, over the app, when the app opens it
//! for the first time, and \ref ble_central_open returns \ref BLECentralStatusNoConsent. Once they
//! agree \ref BLECentralHandlers.session_free is called, and the app can open the API, as can its
//! worker, and so from then on. They cannot agree within a second of the dialog coming up, or of
//! pressing a button: the dialog stays. If they do not, they are asked again when the app is next
//! started, not before. A worker or a watchface does not have them asked: open the API in the app
//! first.
//!
//! A watchface runs with nobody using it. So it can be connected for as long as a worker, not as an
//! app, no button gives it more, and it does without while the battery is low.
//!
//! The phone is out of reach: neither its connection nor its address can be used. The watch neither
//! pairs with accessories nor encrypts its connections to them.
//!
//! Later firmware may give statuses and reasons not listed here: treat them as a failure.
//!
//! @code{.c}
//! static void prv_report(const BLECentralAdvertisement *advertisement, void *context) {
//!   if (prv_is_mine(advertisement)) {
//!     ble_central_scan_stop();
//!     ble_central_connect(&advertisement->address, 5000);
//!   }
//! }
//!
//! static void prv_connected(const BLECentralConnectionInfo *info, void *context) {
//!   ble_central_channel_open(&SERVICE_UUID, &TO_ACCESSORY_UUID, &FROM_ACCESSORY_UUID);
//! }
//!
//! ble_central_open(&(BLECentralHandlers){
//!   .scan_report = prv_report,
//!   .connected = prv_connected,
//! }, NULL);
//! ble_central_scan_start(10000);
//! @endcode
//!   @{

//! Length of a Bluetooth device address, in bytes.
#define BLE_CENTRAL_ADDRESS_LENGTH 6

//! Longest payload of an advertisement, in bytes.
#define BLE_CENTRAL_ADVERTISEMENT_MAX_LENGTH 31

//! Longest value of a characteristic that is read or received, in bytes. The longest one written is
//! the MTU of the connection less 3.
#define BLE_CENTRAL_VALUE_MAX_LENGTH 246

//! Longest message of a channel, in bytes.
#define BLE_CENTRAL_MESSAGE_MAX_LENGTH 1024

//! Most characteristics one \ref ble_central_gatt_discover looks for.
#define BLE_CENTRAL_DISCOVER_MAX_CHARACTERISTICS 4

//! What a call returned, or how what it started went.
typedef enum {
  //! Done, or started.
  BLECentralStatusOk = 0,
  //! An argument is missing or out of range.
  BLECentralStatusInvalidArgs = 1,
  //! This watch or firmware does not have the API.
  BLECentralStatusNotSupported = 2,
  //! \ref ble_central_open was not called.
  BLECentralStatusNotOpen = 3,
  //! In use, by this app, another one or the system.
  BLECentralStatusBusy = 4,
  //! The app may not do it, e.g. connect to the phone.
  BLECentralStatusNotAllowed = 5,
  //! The budget of scanning and connecting time is used up, see \ref ble_central_get_budget; or
  //! too little is left of the time the app, or the worker, can be connected, see
  //! \ref BLECentralUsage.app_connection_left_s.
  BLECentralStatusNoBudget = 6,
  //! Out of memory.
  BLECentralStatusNoMemory = 7,
  //! Bluetooth is off, e.g. in airplane mode.
  BLECentralStatusBluetoothOff = 8,
  //! There is no connection, or it ended.
  BLECentralStatusNotConnected = 9,
  //! There is nothing to stop or to use: no scan, no attempt, or no open channel.
  BLECentralStatusNotActive = 10,
  //! The accessory does not have it, or the characteristic is not one of this connection.
  BLECentralStatusNotFound = 11,
  //! The characteristic does not have the property the operation needs.
  BLECentralStatusNotPermitted = 12,
  //! Longer than the connection or the API takes.
  BLECentralStatusTooLong = 13,
  //! The accessory answered with an error.
  BLECentralStatusRejected = 14,
  //! The accessory wants a paired or encrypted connection, which the watch does not make.
  BLECentralStatusSecurityRequired = 15,
  //! The accessory did not answer in time.
  BLECentralStatusTimeout = 16,
  //! It ended before it was done.
  BLECentralStatusCanceled = 17,
  //! Anything else.
  BLECentralStatusFailed = 18,
  //! The battery is low, and this is a background worker or a watchface: it can not scan nor
  //! connect until the watch is charged. A beacon it waits for is looked for again by then, without
  //! it doing a thing.
  BLECentralStatusLowBattery = 19,
  //! The user did not let the app use Bluetooth, see \ref ble_central_open_with_count.
  BLECentralStatusNoConsent = 20,
} BLECentralStatus;

//! Type of a device address.
typedef enum {
  //! Public address.
  BLECentralAddressTypePublic = 0,
  //! Random address: static, or private and then changing with time.
  BLECentralAddressTypeRandom = 1,
} BLECentralAddressType;

//! Address of an accessory.
typedef struct {
  //! The address, its bytes in the order they are written.
  uint8_t bytes[BLE_CENTRAL_ADDRESS_LENGTH];
  //! Its type, a \ref BLECentralAddressType.
  uint8_t type;
} BLECentralAddress;

//! An advertisement heard by a scan.
typedef struct {
  //! Address of the device, to give to \ref ble_central_connect.
  BLECentralAddress address;
  //! Signal strength in dBm, 127 if not known.
  int8_t rssi;
  //! Whether the device accepts connections.
  bool connectable;
  //! Length of data.
  uint8_t length;
  //! The payload, as it was on the air.
  uint8_t data[BLE_CENTRAL_ADVERTISEMENT_MAX_LENGTH];
} BLECentralAdvertisement;

//! Why a scan ended.
typedef enum {
  //! Its time was up.
  BLECentralScanDoneTimeout = 0,
  //! \ref ble_central_scan_stop stopped it.
  BLECentralScanDoneStopped = 1,
  //! Bluetooth was turned off.
  BLECentralScanDoneBluetoothOff = 2,
  //! The system needed the radio.
  BLECentralScanDoneInterrupted = 3,
} BLECentralScanDoneReason;

//! How a connection goes. The system changes it as the connection is used or not.
typedef struct {
  //! Time between two exchanges with the accessory, in microseconds.
  uint32_t interval_us;
  //! Time without hearing the accessory before the connection counts as lost, in milliseconds.
  uint32_t supervision_timeout_ms;
  //! Exchanges the accessory may skip.
  uint16_t latency;
  //! ATT MTU: 23 until the first operation is done.
  uint16_t mtu;
} BLECentralConnectionInfo;

//! Why a connection, or an attempt to connect, ended.
typedef enum {
  //! \ref ble_central_disconnect ended it.
  BLECentralDisconnectReasonLocal = 0,
  //! The accessory ended it.
  BLECentralDisconnectReasonRemote = 1,
  //! The accessory went silent: out of range, most likely.
  BLECentralDisconnectReasonLost = 2,
  //! Not connected within the time given.
  BLECentralDisconnectReasonConnectTimeout = 3,
  //! The connection could not be made.
  BLECentralDisconnectReasonConnectFailed = 4,
  //! Bluetooth was turned off.
  BLECentralDisconnectReasonBluetoothOff = 5,
  //! The system needed the radio while connecting.
  BLECentralDisconnectReasonInterrupted = 6,
  //! Nothing went over it for too long.
  BLECentralDisconnectReasonIdle = 7,
  //! Anything else.
  BLECentralDisconnectReasonFailed = 8,
  //! The time the app, or the worker, can be connected was used up; or the accessory did not take
  //! the slow parameters once the time with the fast ones was.
  BLECentralDisconnectReasonBudget = 9,
  //! The battery is low, and this is a background worker or a watchface.
  BLECentralDisconnectReasonLowBattery = 10,
} BLECentralDisconnectReason;

//! A characteristic found by \ref ble_central_gatt_discover, valid until the connection ends.
typedef uint16_t BLECentralCharacteristic;

//! No characteristic.
#define BLE_CENTRAL_CHARACTERISTIC_INVALID ((BLECentralCharacteristic)0)

//! Properties of a characteristic, as the Bluetooth specification numbers them.
typedef enum {
  BLECentralPropertyRead = 0x02,
  BLECentralPropertyWriteWithoutResponse = 0x04,
  BLECentralPropertyWrite = 0x08,
  BLECentralPropertyNotify = 0x10,
  BLECentralPropertyIndicate = 0x20,
} BLECentralProperty;

//! What a discovery tells about a characteristic it looked for.
typedef struct {
  //! What names it in the other functions; \ref BLE_CENTRAL_CHARACTERISTIC_INVALID if the service
  //! does not have it.
  BLECentralCharacteristic characteristic;
  //! Its properties, a combination of \ref BLECentralProperty.
  uint8_t properties;
} BLECentralDiscovered;

//! How the values of a characteristic are asked for.
typedef enum {
  //! They are not.
  BLECentralSubscribeOff = 0,
  //! Notifications, which the watch does not acknowledge.
  BLECentralSubscribeNotify = 1,
  //! Indications, which it does.
  BLECentralSubscribeIndicate = 2,
} BLECentralSubscribeMode;

//! Why a message channel closed.
typedef enum {
  //! \ref ble_central_channel_close closed it.
  BLECentralChannelClosedLocal = 0,
  //! It could not be opened; the status tells why.
  BLECentralChannelClosedOpenFailed = 1,
  //! What the accessory sent is not a message.
  BLECentralChannelClosedInvalidData = 2,
  //! The connection ended.
  BLECentralChannelClosedDisconnected = 3,
  //! The accessory sent a message longer than what \ref ble_central_channel_open_with_max_length
  //! was given.
  BLECentralChannelClosedTooLong = 4,
  //! A message failed after the accessory took a part of it: it would take the next one for the
  //! rest. The status tells why. Opening the channel again on the same connection only helps if the
  //! accessory drops what it has of the message; otherwise, disconnect.
  BLECentralChannelClosedSendFailed = 5,
} BLECentralChannelClosedReason;

//! The iBeacon frame \ref ble_central_watch_start looks for in advertisements.
typedef struct {
  //! Proximity UUID of the beacon.
  Uuid uuid;
  //! Major and minor numbers, for those below that are to match.
  uint16_t major;
  uint16_t minor;
  //! Whether the major number has to match; any does otherwise.
  bool match_major;
  //! Whether the minor number has to match; any does otherwise.
  bool match_minor;
} BLECentralBeaconPattern;

//! A beacon found by \ref ble_central_watch_start.
typedef struct {
  //! Address of the device, to give to \ref ble_central_connect.
  BLECentralAddress address;
  //! Signal strength in dBm, 127 if not known.
  int8_t rssi;
  //! Its major and minor numbers.
  uint16_t major;
  uint16_t minor;
  //! The signal strength at one meter that the beacon tells, in dBm.
  int8_t measured_power;
} BLECentralBeacon;

//! An advertisement was heard; each device is reported once per scan.
//! @param advertisement The advertisement, valid during the call.
//! @param context As given to \ref ble_central_open, here and in the other handlers.
typedef void (*BLECentralScanReportHandler)(const BLECentralAdvertisement *advertisement,
                                            void *context);

//! The scan ended: once per scan started, after its last report.
typedef void (*BLECentralScanDoneHandler)(BLECentralScanDoneReason reason, void *context);

//! The accessory is connected.
//! @param info How the connection goes, valid during the call.
typedef void (*BLECentralConnectedHandler)(const BLECentralConnectionInfo *info, void *context);

//! The connection ended, or the attempt to connect did: once per \ref ble_central_connect, after
//! every other event of the connection.
typedef void (*BLECentralDisconnectedHandler)(BLECentralDisconnectReason reason, void *context);

//! A discovery is done.
//! @param status \ref BLECentralStatusOk if the service was found, even without some of the
//! characteristics.
//! @param discovered One per characteristic asked for, in that order; valid during the call.
//! @param count How many; 0 if the status is not \ref BLECentralStatusOk.
typedef void (*BLECentralDiscoverDoneHandler)(BLECentralStatus status,
                                              const BLECentralDiscovered *discovered, size_t count,
                                              void *context);

//! A read is done.
//! @param data The value, valid during the call.
//! @param length Its length.
typedef void (*BLECentralReadDoneHandler)(BLECentralCharacteristic characteristic,
                                          BLECentralStatus status, const uint8_t *data,
                                          size_t length, void *context);

//! A write, or a subscription, is done.
typedef void (*BLECentralOperationDoneHandler)(BLECentralCharacteristic characteristic,
                                               BLECentralStatus status, void *context);

//! A value came from a characteristic subscribed to, possibly before the subscription is done.
//! @param data The value, valid during the call.
//! @param length Its length.
typedef void (*BLECentralValueHandler)(BLECentralCharacteristic characteristic, const uint8_t *data,
                                       size_t length, void *context);

//! The message channel is open.
typedef void (*BLECentralChannelOpenedHandler)(void *context);

//! A message was sent, or could not be.
typedef void (*BLECentralChannelSentHandler)(BLECentralStatus status, void *context);

//! A message came.
//! @param data The message, valid during the call.
//! @param length Its length, 1 to the longest the channel was opened for.
typedef void (*BLECentralChannelMessageHandler)(const uint8_t *data, size_t length, void *context);

//! The message channel closed, or did not open: once per \ref ble_central_channel_open.
//! @param status Why it did not open, for \ref BLECentralChannelClosedOpenFailed, or why the
//! message failed, for \ref BLECentralChannelClosedSendFailed.
typedef void (*BLECentralChannelClosedHandler)(BLECentralChannelClosedReason reason,
                                               BLECentralStatus status, void *context);

//! Advertisements, values or messages were lost, because the app was behind. Other events never
//! are.
//! @param count How many, since the last time.
typedef void (*BLECentralEventsLostHandler)(uint32_t count, void *context);

//! The beacon given to \ref ble_central_watch_start is near. The system goes on looking for it,
//! after a pause.
//! @param beacon What was heard, valid during the call.
typedef void (*BLECentralBeaconFoundHandler)(const BLECentralBeacon *beacon, void *context);

//! For a worker: its app opened the API, which ended everything the worker had started. This is
//! the only thing told of it: no other handler is called for what ended, nor for what came before
//! but was not told yet. The functions return \ref BLECentralStatusNotOpen from then on, possibly
//! before this is called, but those that need nothing open.
//!
//! If the worker has \ref BLECentralHandlers.session_free, it is called later. Otherwise the API is
//! closed for the worker once this returns.
//! @param context As given to \ref ble_central_open.
typedef void (*BLECentralSessionTakenHandler)(void *context);

//! For a worker: the API is free, after its app had taken it, or after \ref ble_central_open
//! returned \ref BLECentralStatusBusy. For an app, too: the user let it use the API, after
//! \ref ble_central_open returned \ref BLECentralStatusNoConsent.
//!
//! So \ref ble_central_open can be called, here or later. Nothing is open yet. Another app may be
//! faster: \ref ble_central_open then returns \ref BLECentralStatusBusy again, and for a worker
//! this is called again once it is free. \ref ble_central_close ends the waiting.
//! @param context As given to \ref ble_central_open.
typedef void (*BLECentralSessionFreeHandler)(void *context);

//! Handlers of the events, each NULL if not needed. Later SDKs may add more at the end.
typedef struct {
  BLECentralScanReportHandler scan_report;
  BLECentralScanDoneHandler scan_done;
  BLECentralConnectedHandler connected;
  BLECentralDisconnectedHandler disconnected;
  BLECentralDiscoverDoneHandler discover_done;
  BLECentralReadDoneHandler read_done;
  BLECentralOperationDoneHandler write_done;
  BLECentralOperationDoneHandler subscribe_done;
  BLECentralValueHandler value;
  BLECentralChannelOpenedHandler channel_opened;
  BLECentralChannelSentHandler channel_sent;
  BLECentralChannelMessageHandler channel_message;
  BLECentralChannelClosedHandler channel_closed;
  BLECentralEventsLostHandler events_lost;
  BLECentralBeaconFoundHandler beacon_found;
  BLECentralSessionTakenHandler session_taken;
  BLECentralSessionFreeHandler session_free;
} BLECentralHandlers;

//! What the app cost since it called \ref ble_central_open.
typedef struct {
  //! Time spent scanning, in milliseconds.
  uint32_t scan_ms;
  //! Time spent trying to connect, in milliseconds.
  uint32_t connecting_ms;
  //! Time spent connected, in milliseconds.
  uint32_t connected_ms;
  //! Events lost.
  uint32_t events_lost;
} BLECentralStats;

//! What looking for a beacon cost, and gave, since the app called \ref ble_central_open.
typedef struct {
  //! Time the system spent scanning for it, in milliseconds. Neither in \ref BLECentralStats nor
  //! taken out of the budget.
  uint32_t scan_ms;
  //! Times it was found.
  uint32_t matches;
} BLECentralWatchStats;

//! What an app and its background worker cost together, whichever of them had the API open. It is
//! counted from when one of them first opened it, goes on when the API is closed, taken and opened
//! again, and starts anew when the watch restarts, or when too many other apps used the API since:
//! a different \ref BLECentralUsage.started tells, so that earlier figures can be added up. Times
//! are in seconds unless their name says otherwise. Later SDKs may add more at the end.
typedef struct {
  //! When the count started, by the clock of the watch then.
  uint32_t started;
  //! How long ago that was, whatever happened to the clock.
  uint32_t counted_s;
  //! Time a beacon was looked for, from \ref ble_central_watch_start until it was stopped.
  uint32_t watch_s;
  //! How much of it the watch lay still, so that nothing was scanned for.
  uint32_t still_s;
  //! Time the system spent scanning for the beacon.
  uint32_t watch_scan_s;
  //! Times it started to scan for the beacon.
  uint32_t watch_scans;
  //! Times the beacon was found.
  uint32_t beacons;
  //! Times the accelerometer was read to tell whether the watch moves.
  uint32_t motion_samples;
  //! Time spent in scans of \ref ble_central_scan_start, and their number.
  uint32_t scan_s;
  uint32_t scans;
  //! Time spent trying to connect, and the number of attempts.
  uint32_t connecting_s;
  uint32_t attempts;
  //! Time spent connected, and the number of connections.
  uint32_t connected_s;
  uint32_t connections;
  //! How much of the time connected went with the fast parameters, which cost the most.
  uint32_t fast_s;
  //! Times the battery got low while the worker, or a watchface, had the API open, so that nothing
  //! went on in the background until it was charged.
  uint32_t low_battery_pauses;
  //! What follows is not a count, but how it is now. How long the app and its worker together can
  //! still be connected with the fast parameters. Used up, the connection goes on, only slower:
  //! each exchange takes about half a second.
  uint32_t fast_left_s;
  //! How long the app, and how long the worker or a watchface, can still be connected. Used up, the
  //! connection ends with \ref BLECentralDisconnectReasonBudget, and \ref ble_central_connect is
  //! refused with \ref BLECentralStatusNoBudget until some of it is back. It comes back with time,
  //! connected or not, and a press of a button gives all of the app's back. A restart of the watch
  //! gives back everything.
  uint32_t app_connection_left_s;
  uint32_t worker_connection_left_s;
  //! 1 while the battery is low, so that nothing goes on in the background, 0 otherwise.
  uint32_t background_paused;
  //! A count again: how long the receiver was on in watch_scan_s, in milliseconds. It is what
  //! watching for a beacon costs the most.
  uint32_t watch_receive_ms;
  //! How long it can still be on, in milliseconds, whichever app watches: the less is left, the
  //! less often the system listens, so that it takes longer to find a beacon, up to about 10
  //! seconds. It comes back with time.
  uint32_t watch_receive_left_ms;
} BLECentralUsage;

//! Start using the API, with the first handlers of a \ref BLECentralHandlers. Use
//! \ref ble_central_open, which counts those the app was built with.
//! @param handler_count How many the structure has.
//! @param handlers The handlers; copied.
//! @param context Given to the handlers.
//! @return \ref BLECentralStatusOk; \ref BLECentralStatusBusy if it is open already, here or in
//! another app or worker, but for an app's own worker, from which the app takes it. A worker that
//! has \ref BLECentralHandlers.session_free waits after \ref BLECentralStatusBusy, with the
//! handlers and the context given last, until that is called. \ref BLECentralStatusNoConsent if the
//! user did not let the app use the API; it then waits likewise, as its worker does.
BLECentralStatus ble_central_open_with_count(size_t handler_count,
                                             const BLECentralHandlers *handlers, void *context);

//! Start using the API: ble_central_open(const BLECentralHandlers *handlers, void *context). See
//! \ref ble_central_open_with_count for what it returns.
#define ble_central_open(...) \
  ble_central_open_with_count(sizeof(BLECentralHandlers) / sizeof(void (*)(void)), __VA_ARGS__)

//! Stop using the API, or waiting until it is free: ends the scan, the channel and the connection.
//! No handler is called any more. Safe while not open.
void ble_central_close(void);

//! Listen for advertisements. Ends by itself.
//! @param duration_ms For how long, in milliseconds; cut to what the system and the budget allow.
//! It takes whole seconds of the budget, one at least, however soon it ends.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.scan_done will follow;
//! \ref BLECentralStatusBusy if a scan is going on, or an attempt to connect.
BLECentralStatus ble_central_scan_start(uint32_t duration_ms);

//! Stop the scan. \ref BLECentralHandlers.scan_done follows; an accessory can be connected to
//! without waiting for it.
BLECentralStatus ble_central_scan_stop(void);

//! Connect to an accessory. Not while a scan is going on.
//! @param address Its address, as a scan reported it.
//! @param timeout_ms For how long to try, in milliseconds; cut to what the system and the budget
//! allow. A second of it takes as much of the budget as 5 s of scanning, and each fifth of a second
//! begun is paid whole.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.disconnected will follow, with
//! \ref BLECentralHandlers.connected before it if it succeeds;
//! \ref BLECentralStatusNotAllowed if the address is the phone's.
BLECentralStatus ble_central_connect(const BLECentralAddress *address, uint32_t timeout_ms);

//! End the connection, or the attempt. \ref BLECentralHandlers.disconnected follows.
BLECentralStatus ble_central_disconnect(void);

//! Get how the connection goes now.
//! @param[out] info Set if connected.
//! @return Whether there is a connection.
bool ble_central_get_connection_info(BLECentralConnectionInfo *info);

//! Look for a service of the accessory, and characteristics in it.
//! @param service The service.
//! @param characteristics The characteristics.
//! @param count How many: 1 to \ref BLE_CENTRAL_DISCOVER_MAX_CHARACTERISTICS.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.discover_done will follow.
BLECentralStatus ble_central_gatt_discover(const Uuid *service, const Uuid *characteristics,
                                           size_t count);

//! Read the value of a characteristic: at most the MTU less 1 bytes of it.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.read_done will follow;
//! \ref BLECentralStatusBusy if too many operations are waiting, here and in the functions below.
BLECentralStatus ble_central_gatt_read(BLECentralCharacteristic characteristic);

//! Write the value of a characteristic, which the accessory confirms.
//! @param data The value; copied.
//! @param length Its length: 1 to the MTU less 3.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.write_done will follow.
BLECentralStatus ble_central_gatt_write(BLECentralCharacteristic characteristic,
                                        const uint8_t *data, size_t length);

//! Ask for the values of a characteristic as they change, or stop.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.subscribe_done will follow.
BLECentralStatus ble_central_gatt_subscribe(BLECentralCharacteristic characteristic,
                                            BLECentralSubscribeMode mode);

//! Open a message channel over two characteristics of a service. Each message goes as its length in
//! two bytes, most significant first, then its bytes, cut in as many values as it takes.
//! @param service The service.
//! @param to_accessory The characteristic the watch writes to.
//! @param from_accessory The characteristic the accessory sends indications of.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.channel_closed will follow, with
//! \ref BLECentralHandlers.channel_opened before it if it succeeds.
BLECentralStatus ble_central_channel_open(const Uuid *service, const Uuid *to_accessory,
                                          const Uuid *from_accessory);

//! Open a message channel for messages of at most a given length from the accessory. The app or
//! worker keeps a buffer of that length on its heap while the channel is open, and none if it is
//! \ref BLE_CENTRAL_VALUE_MAX_LENGTH or less; \ref ble_central_channel_open is the same with
//! \ref BLE_CENTRAL_MESSAGE_MAX_LENGTH. What is sent is not limited by it, and takes no memory.
//! @param max_length The longest message, 1 to \ref BLE_CENTRAL_MESSAGE_MAX_LENGTH. If a longer one
//! comes, none of it is given to the app, and the channel closes with
//! \ref BLECentralChannelClosedTooLong; the connection stays.
//! @return As \ref ble_central_channel_open.
BLECentralStatus ble_central_channel_open_with_max_length(const Uuid *service,
                                                          const Uuid *to_accessory,
                                                          const Uuid *from_accessory,
                                                          size_t max_length);

//! Send a message, one at a time. What the accessory answers can come before
//! \ref BLECentralHandlers.channel_sent does, and another message cannot be sent until then.
//! @param data The message; copied.
//! @param length Its length: 1 to \ref BLE_CENTRAL_MESSAGE_MAX_LENGTH.
//! @return \ref BLECentralStatusOk if \ref BLECentralHandlers.channel_sent will follow.
BLECentralStatus ble_central_channel_send(const uint8_t *data, size_t length);

//! Close the channel; the connection stays. \ref BLECentralHandlers.channel_closed follows.
BLECentralStatus ble_central_channel_close(void);

//! Have the system look for a beacon until \ref ble_central_watch_stop or \ref ble_central_close,
//! and call \ref BLECentralHandlers.beacon_found when it is near. The app or worker sleeps
//! meanwhile. One beacon at a time.
//!
//! The system scans in the background, and not all the time: only while the watch moved lately, as
//! one that lies still stays as near as it was; not while the app scans, connects or is connected;
//! not while something else needs the radio; and not for a while after the beacon was found or a
//! connection ended. It goes on by itself after each of these, and after Bluetooth was turned off
//! and on. After some minutes it listens less often, to spare the battery, see
//! \ref BLECentralUsage.watch_receive_left_ms.
//! @param pattern The beacon; copied.
//! @return \ref BLECentralStatusOk, also while Bluetooth is off; \ref BLECentralStatusBusy if it
//! looks for one already.
BLECentralStatus ble_central_watch_start(const BLECentralBeaconPattern *pattern);

//! Stop looking for the beacon. \ref BLECentralHandlers.beacon_found is not called any more.
BLECentralStatus ble_central_watch_stop(void);

//! Get what looking for a beacon cost, and gave, since the app called \ref ble_central_open.
//! @param[out] stats Set if the API is open.
//! @return Whether it is.
bool ble_central_get_watch_stats(BLECentralWatchStats *stats);

//! Get the time the app may still spend scanning now, in milliseconds. Trying to connect takes it
//! as well, 5 times as fast: the radio listens for 5 times as much of the time as in a scan. It
//! refills with time, and neither closing the API nor restarting the app changes it. A scan or an
//! attempt takes all it may need when it starts, and gives back what it did not use when it ends:
//! see \ref ble_central_scan_start and \ref ble_central_connect for what is not given back. With
//! less than a second left neither starts.
//! @return The time; UINT32_MAX if it is not limited, 0 if the API is not open.
uint32_t ble_central_get_budget(void);

//! Get what the app cost since it called \ref ble_central_open.
//! @param[out] stats Set if the API is open.
//! @return Whether it is.
bool ble_central_get_stats(BLECentralStats *stats);

//! Get what the app and its worker cost together, with the size of the structure. Use
//! \ref ble_central_get_usage, which gives the one the app was built with.
//! @param[out] usage Set, with zeros where this firmware does not know a figure.
//! @param size The size of the structure.
//! @return Whether either of them opened the API since the watch restarted, and is remembered.
bool ble_central_get_usage_with_size(BLECentralUsage *usage, size_t size);

//! Get what the app and its worker cost together: ble_central_get_usage(BLECentralUsage *usage).
//! The API does not have to be open, so an app can ask without taking it from its worker. See
//! \ref ble_central_get_usage_with_size for what it returns.
#define ble_central_get_usage(usage) ble_central_get_usage_with_size(usage, sizeof(*(usage)))

//!   @} // end addtogroup BLECentral
//! @} // end addtogroup Foundation
