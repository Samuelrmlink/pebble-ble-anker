/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//! @addtogroup Foundation
//! @{
//!   @addtogroup AppCrypto Cryptography
//!   \brief Random numbers, hashes, key agreement and authenticated encryption.
//!
//! Each call computes one thing from what it is given and returns once it is done. The system keeps
//! no keys: they are the app's to store. Apps and background workers may use it.
//!
//! \ref app_crypto_p256_generate and \ref app_crypto_p256_ecdh take long, and the app does nothing
//! else meanwhile: do not call them where a delay would show, e.g. in an animation. They can be
//! called 8 times in a row, both together, and then once every 10 seconds, by the app and by its
//! background worker each; else they return \ref AppCryptoStatusTooOften. Closing the app and
//! starting it again does not change that.
//!
//! Unless its description says otherwise, a call that does not return \ref AppCryptoStatusOk leaves
//! what it was to write as it was. The result of a hash, of an HMAC and of an agreement may go
//! where its arguments are. Later firmware may return statuses not listed here: treat them as a
//! failure.
//!
//! @code{.c}
//! // Agree on a key with someone whose public key came as peer
//! uint8_t shared[APP_CRYPTO_P256_SECRET_LENGTH];
//! if (app_crypto_p256_ecdh(my_private_key, peer, shared) != AppCryptoStatusOk) {
//!   return;
//! }
//! uint8_t digest[APP_CRYPTO_SHA256_LENGTH];
//! app_crypto_sha256(shared, sizeof(shared), digest);
//!
//! // Encrypt a message in place. No nonce may be used twice with a key
//! uint8_t tag[APP_CRYPTO_AES_GCM_TAG_LENGTH];
//! app_crypto_aes128_gcm_seal(&(AppCryptoAesGcm){
//!   .key = digest,
//!   .nonce = nonce,
//!   .nonce_length = sizeof(nonce),
//!   .input = message,
//!   .output = message,
//!   .length = message_length,
//! }, tag);
//! @endcode
//!   @{

//! Longest data one call hashes, authenticates, encrypts or decrypts, in bytes.
#define APP_CRYPTO_DATA_MAX_LENGTH 1024

//! Most random bytes one call gives.
#define APP_CRYPTO_RANDOM_MAX_LENGTH 256

//! Length of a SHA-1 digest, in bytes.
#define APP_CRYPTO_SHA1_LENGTH 20

//! Length of a SHA-256 digest and of an HMAC-SHA256, in bytes.
#define APP_CRYPTO_SHA256_LENGTH 32

//! Longest key of \ref app_crypto_hmac_sha256, in bytes. HMAC uses the SHA-256 of a longer one.
#define APP_CRYPTO_HMAC_KEY_MAX_LENGTH 64

//! Length of a P-256 private key, in bytes: the number, its most significant byte first.
#define APP_CRYPTO_P256_PRIVATE_KEY_LENGTH 32

//! Length of a P-256 public key, in bytes: 0x04, X and Y, their most significant byte first.
#define APP_CRYPTO_P256_PUBLIC_KEY_LENGTH 65

//! Length of the secret \ref app_crypto_p256_ecdh agrees on, in bytes.
#define APP_CRYPTO_P256_SECRET_LENGTH 32

//! Length of an AES-128 key, in bytes.
#define APP_CRYPTO_AES128_KEY_LENGTH 16

//! Length of the tag of AES-GCM, in bytes.
#define APP_CRYPTO_AES_GCM_TAG_LENGTH 16

//! Shortest nonce of AES-GCM, in bytes. Use 12 unless a protocol asks for another length.
#define APP_CRYPTO_AES_GCM_NONCE_MIN_LENGTH 4

//! Longest nonce of AES-GCM, in bytes.
#define APP_CRYPTO_AES_GCM_NONCE_MAX_LENGTH 16

//! Longest additional data of AES-GCM, in bytes.
#define APP_CRYPTO_AES_GCM_ADDITIONAL_DATA_MAX_LENGTH 256

//! What a call returned.
typedef enum {
  //! Done.
  AppCryptoStatusOk = 0,
  //! An argument is missing or out of range, or buffers overlap that must not.
  AppCryptoStatusInvalidArgs = 1,
  //! This watch or firmware does not have the API.
  AppCryptoStatusNotSupported = 2,
  //! Longer than the call takes.
  AppCryptoStatusTooLong = 3,
  //! The private key is zero, or not less than the order of the curve.
  AppCryptoStatusInvalidKey = 4,
  //! The public key is not an uncompressed point of the curve.
  AppCryptoStatusInvalidPoint = 5,
  //! The tag does not match: the key is another one, or the data was changed.
  AppCryptoStatusAuthFailed = 6,
  //! The system is out of memory: try again later.
  AppCryptoStatusNoMemory = 7,
  //! Anything else, e.g. the random number generator failed.
  AppCryptoStatusFailed = 8,
  //! P-256 was used too often lately, and nothing was computed: try again in 10 seconds, not at
  //! once.
  AppCryptoStatusTooOften = 9,
} AppCryptoStatus;

//! A message for \ref app_crypto_aes128_gcm_seal or \ref app_crypto_aes128_gcm_open.
typedef struct {
  //! The key, of \ref APP_CRYPTO_AES128_KEY_LENGTH bytes.
  const uint8_t *key;
  //! The nonce. Two messages sealed with one key must not have the same.
  const uint8_t *nonce;
  //! Length of the nonce, \ref APP_CRYPTO_AES_GCM_NONCE_MIN_LENGTH to
  //! \ref APP_CRYPTO_AES_GCM_NONCE_MAX_LENGTH.
  size_t nonce_length;
  //! What the tag covers besides the message, and is not encrypted. May be NULL if there is none.
  const uint8_t *additional_data;
  //! Its length, up to \ref APP_CRYPTO_AES_GCM_ADDITIONAL_DATA_MAX_LENGTH.
  size_t additional_data_length;
  //! What to encrypt or decrypt. May be NULL if length is 0.
  const uint8_t *input;
  //! Where the result goes: the same as input, or a buffer that does not overlap it. May be NULL if
  //! length is 0.
  uint8_t *output;
  //! Length of both, up to \ref APP_CRYPTO_DATA_MAX_LENGTH.
  size_t length;
} AppCryptoAesGcm;

//! Get random bytes from the watch's hardware generator, good for keys and nonces.
//! @param[out] buffer Where to put them. All zero if the call fails: do not use it then.
//! @param length How many, up to \ref APP_CRYPTO_RANDOM_MAX_LENGTH.
//! @return \ref AppCryptoStatusOk, or why there are none.
AppCryptoStatus app_crypto_random(uint8_t *buffer, size_t length);

//! Compute a SHA-1 digest. For protocols that need it: SHA-1 is broken, use SHA-256 in new ones.
//! @param data What to hash. May be NULL if length is 0.
//! @param length Its length, up to \ref APP_CRYPTO_DATA_MAX_LENGTH.
//! @param[out] digest Where to put the digest, \ref APP_CRYPTO_SHA1_LENGTH bytes.
//! @return \ref AppCryptoStatusOk, or what went wrong.
AppCryptoStatus app_crypto_sha1(const uint8_t *data, size_t length, uint8_t *digest);

//! Compute a SHA-256 digest.
//! @param data What to hash. May be NULL if length is 0.
//! @param length Its length, up to \ref APP_CRYPTO_DATA_MAX_LENGTH.
//! @param[out] digest Where to put the digest, \ref APP_CRYPTO_SHA256_LENGTH bytes.
//! @return \ref AppCryptoStatusOk, or what went wrong.
AppCryptoStatus app_crypto_sha256(const uint8_t *data, size_t length, uint8_t *digest);

//! Compute an HMAC-SHA256. Compare one received with \ref app_crypto_equal, not memcmp.
//! @param key The key. May be NULL if key_length is 0.
//! @param key_length Its length, up to \ref APP_CRYPTO_HMAC_KEY_MAX_LENGTH.
//! @param data What to authenticate. May be NULL if length is 0.
//! @param length Its length, up to \ref APP_CRYPTO_DATA_MAX_LENGTH.
//! @param[out] mac Where to put the code, \ref APP_CRYPTO_SHA256_LENGTH bytes.
//! @return \ref AppCryptoStatusOk, or what went wrong.
AppCryptoStatus app_crypto_hmac_sha256(const uint8_t *key, size_t key_length, const uint8_t *data,
                                       size_t length, uint8_t *mac);

//! Generate a P-256 key pair from the watch's hardware random number generator.
//! @param[out] private_key Where to put the private key,
//!   \ref APP_CRYPTO_P256_PRIVATE_KEY_LENGTH bytes.
//! @param[out] public_key Where to put the public key,
//!   \ref APP_CRYPTO_P256_PUBLIC_KEY_LENGTH bytes. Must not overlap private_key.
//! @return \ref AppCryptoStatusOk, or what went wrong.
AppCryptoStatus app_crypto_p256_generate(uint8_t *private_key, uint8_t *public_key);

//! Agree on a secret with the owner of another P-256 key pair (ECDH).
//!
//! The public key is checked to be a point of the curve before it is used with the private one.
//! @param private_key One's own private key, \ref APP_CRYPTO_P256_PRIVATE_KEY_LENGTH bytes.
//! @param public_key The other's public key, \ref APP_CRYPTO_P256_PUBLIC_KEY_LENGTH bytes.
//! @param[out] secret Where to put the secret, \ref APP_CRYPTO_P256_SECRET_LENGTH bytes: the X
//!   coordinate of the shared point. Not a key yet: derive keys from it with a hash.
//! @return \ref AppCryptoStatusOk, \ref AppCryptoStatusInvalidPoint,
//!   \ref AppCryptoStatusInvalidKey, or what else went wrong.
AppCryptoStatus app_crypto_p256_ecdh(const uint8_t *private_key, const uint8_t *public_key,
                                     uint8_t *secret);

//! Encrypt and authenticate a message with AES-128-GCM.
//! @param message The message, its key and its nonce.
//! @param[out] tag Where to put the tag, \ref APP_CRYPTO_AES_GCM_TAG_LENGTH bytes. Must not overlap
//!   the output.
//! @return \ref AppCryptoStatusOk, or what went wrong.
AppCryptoStatus app_crypto_aes128_gcm_seal(const AppCryptoAesGcm *message, uint8_t *tag);

//! Decrypt a message sealed with AES-128-GCM, if it is authentic.
//!
//! If it is not, the output is all zero, and with it the input if they are the same buffer.
//! @param message The message, its key and its nonce.
//! @param tag The tag it came with, \ref APP_CRYPTO_AES_GCM_TAG_LENGTH bytes. Must not overlap the
//!   output.
//! @return \ref AppCryptoStatusOk, \ref AppCryptoStatusAuthFailed, or what else went wrong.
AppCryptoStatus app_crypto_aes128_gcm_open(const AppCryptoAesGcm *message, const uint8_t *tag);

//! Compare two buffers in a time that does not tell where they differ.
//! @param a One of them.
//! @param b The other.
//! @param length Length of both, in bytes.
//! @return Whether they are the same.
bool app_crypto_equal(const uint8_t *a, const uint8_t *b, size_t length);

//!   @} // end addtogroup AppCrypto
//! @} // end addtogroup Foundation
