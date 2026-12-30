// Copyright 2019-2026 The NATS Authors
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "natsp.h"
#include "mem.h"
#include "util.h"
#include "crypto.h"
#include "nkeys.h"

// PREFIX_BYTE_SEED is the version byte used for encoded NATS Seeds
#define PREFIX_BYTE_SEED    ((char) (18 << 3))  // Base32-encodes to 'S...'

static uint16_t
_getUInt16LittleEndian(char *src)
{
    uint16_t b0 = (uint16_t) (src[0] & 0xFF);
    uint16_t b1 = (uint16_t) (src[1] & 0xFF);

    return (b0 | b1<<8);
}

// Seed string lengths, classical and post-quantum.
#define NKEYS_SEED_LEN      58
#define NKEYS_PQ_SEED_LEN   61

// Header sizes in bytes. A post-quantum seed header is S<Role>PQ<Param> (25
// bits) and 7 reserved zero bits; its public key header (NKEYS_PQ_PUBKEY_HDR)
// is <Role>PQ<Param> (20 bits), the isID bit and 3 reserved zero bits.
#define NKEYS_SEED_HDR      2
#define NKEYS_PQ_SEED_HDR   4

static bool
_isRole(char role)
{
    switch (role)
    {
        case 'O': case 'A': case 'U': case 'N': case 'C': case 'X':
            return true;
        default:
            return false;
    }
}

// Checks the reserved bits and the param of a post-quantum header.
static natsStatus
_decodePQSeedHeader(const char *encodedSeed, const unsigned char *raw, natsKeyAlg *alg)
{
    char role  = encodedSeed[1];
    char param = encodedSeed[4];

    if ((raw[3] & 0x7F) != 0)
        return nats_setError(NATS_ERR, "%s: invalid header", NKEYS_INVALID_SEED);

    switch (param)
    {
        case '2': *alg = natsKeyAlg_MLDSA44; break;
        case '3': *alg = natsKeyAlg_MLDSA65; break;
        case '5': *alg = natsKeyAlg_MLDSA87; break;
        case 'W': *alg = natsKeyAlg_XWingMLDSA44; break;
        default:
            return nats_setError(NATS_ERR, "%s: invalid header", NKEYS_INVALID_SEED);
    }
    // The curve key (W) goes only with role X, and role X only with it.
    if ((role == 'X') != (*alg == natsKeyAlg_XWingMLDSA44))
        return nats_setError(NATS_ERR, "%s: role %c does not go with param %c",
                             NKEYS_INVALID_SEED, role, param);

    return NATS_OK;
}

// A post-quantum seed starts with S<Role>PQ, for example "SUPQ":
//   [0] 'S', the seed prefix
//   [1] the role: 'O', 'A', 'U', 'N', 'C' or 'X' (curve)
//   [2] 'P'
//   [3] 'Q'
// 'S' and "PQ" are matched here; natsKeys_DecodeSeed validates the role.
// The checks run in order and stop at the first mismatch, so a short string is
// not over-read.
bool
natsKeys_IsPQSeed(const char *encodedSeed)
{
    return ((encodedSeed != NULL) && (encodedSeed[0] == 'S') && (encodedSeed[1] != '\0')
            && (encodedSeed[2] == 'P') && (encodedSeed[3] == 'Q'));
}

natsStatus
natsKeys_DecodeSeed(const char *encodedSeed, natsKeySeed *seed)
{
    natsStatus      s       = NATS_OK;
    unsigned char   raw[NKEYS_PQ_SEED_HDR + NKEYS_SEED_BYTES + 2];
    int             len     = (int) strlen(encodedSeed);
    int             rawLen  = 0;
    natsKeyAlg      alg     = natsKeyAlg_Ed25519;
    int             hdrLen;
    int             expLen;
    bool            pq;

    memset(seed, 0, sizeof(*seed));

    // Classify as post-quantum first, and never fall back to the classical
    // layout for a string with a post-quantum header.
    pq     = natsKeys_IsPQSeed(encodedSeed);
    hdrLen = (pq ? NKEYS_PQ_SEED_HDR : NKEYS_SEED_HDR);
    expLen = (pq ? NKEYS_PQ_SEED_LEN : NKEYS_SEED_LEN);

    if (len != expLen)
        return nats_setError(NATS_ERR, "%s: %d characters, expected %d",
                             NKEYS_INVALID_SEED, len, expLen);

    // At this length, canonical base32 gives hdrLen + 34 bytes. In both
    // layouts, character 1 is the role.
    s = nats_Base32_DecodeString(encodedSeed, (char*) raw, (int) sizeof(raw), &rawLen);
    if (s != NATS_OK)
        s = nats_setError(NATS_ERR, "%s: %s", NKEYS_INVALID_SEED, NKEYS_INVALID_ENCODED_KEY);
    else if (!nats_CRC16_Validate(raw, rawLen - 2, _getUInt16LittleEndian((char*) (raw + rawLen - 2))))
        s = nats_setError(NATS_ERR, "%s: %s", NKEYS_INVALID_SEED, NKEYS_INVALID_CHECKSUM);
    else if (((raw[0] & 0xF8) != (unsigned char) PREFIX_BYTE_SEED) || !_isRole(encodedSeed[1]))
        s = nats_setError(NATS_ERR, "%s: %s", NKEYS_INVALID_SEED, NKEYS_INVALID_PREFIX);
    else if (pq)
        s = _decodePQSeedHeader(encodedSeed, raw, &alg);
    else if ((raw[1] & 0x3F) != 0) // The bits after a classical role must be zero.
        s = nats_setError(NATS_ERR, "%s: %s", NKEYS_INVALID_SEED, NKEYS_INVALID_PREFIX);
    else if (encodedSeed[1] == 'X')
        alg = natsKeyAlg_X25519;

    if (s == NATS_OK)
    {
        int i;

        seed->alg  = alg;
        seed->role = encodedSeed[1];
        memcpy(seed->seed, raw + hdrLen, NKEYS_SEED_BYTES);
        // The public key's header is the seed's without the 'S' (5 bits);
        // the bits left at the end are zero.
        seed->pubHdrLen = hdrLen - 1;
        for (i=0; i<seed->pubHdrLen; i++)
            seed->pubHdr[i] = (unsigned char) ((raw[i] << 5) | (raw[i+1] >> 3));
    }
    natsCrypto_Clear((void*) raw, (int) sizeof(raw));
    return NATS_UPDATE_ERR_STACK(s);
}

natsMLDSAParam
natsKeys_MLDSAParam(natsKeyAlg alg)
{
    switch (alg)
    {
        case natsKeyAlg_MLDSA44: return natsMLDSA_44;
        case natsKeyAlg_MLDSA65: return natsMLDSA_65;
        case natsKeyAlg_MLDSA87: return natsMLDSA_87;
        default:                 return (natsMLDSAParam) 0;
    }
}

natsStatus
natsKeys_Sign(const char *encodedSeed,
              const unsigned char *context, int contextLen,
              const unsigned char *input, int inputLen,
              unsigned char *sig, int sigMax, int *sigLen)
{
    natsStatus      s;
    natsKeySeed     seed;

    if ((sig == NULL) || (sigLen == NULL) || (inputLen < 0) || ((inputLen > 0) && (input == NULL)))
        return nats_setDefaultError(NATS_INVALID_ARG);

    *sigLen = 0;

    s = natsCrypto_CheckContext(context, contextLen);
    IFOK(s, natsKeys_DecodeSeed(encodedSeed, &seed));
    if (s != NATS_OK)
        return NATS_UPDATE_ERR_STACK(s);

    switch (seed.alg)
    {
        case natsKeyAlg_Ed25519:
            if (contextLen > 0)
                s = nats_setError(NATS_INVALID_ARG, "%s", NKEYS_ED25519_NO_CONTEXT);
            else if (sigMax < NATS_CRYPTO_SIGN_BYTES)
            {
                *sigLen = NATS_CRYPTO_SIGN_BYTES;
                s = nats_setError(NATS_INSUFFICIENT_BUFFER, "signature needs %d bytes, buffer has %d",
                                  NATS_CRYPTO_SIGN_BYTES, sigMax);
            }
            IFOK(s, natsCrypto_Sign(seed.seed, input, inputLen, sig));
            if (s == NATS_OK)
                *sigLen = NATS_CRYPTO_SIGN_BYTES;
            break;
        case natsKeyAlg_X25519:
        case natsKeyAlg_XWingMLDSA44:
            s = nats_setError(NATS_ERR, "%s", NKEYS_CURVE_SEED_CANNOT_SIGN);
            break;
        case natsKeyAlg_MLDSA44:
        case natsKeyAlg_MLDSA65:
        case natsKeyAlg_MLDSA87:
            if (!natsCrypto_MLDSAAvailable())
                s = nats_setError(NATS_ILLEGAL_STATE, "%s", NATS_CRYPTO_NO_PQ_SUPPORT_ERR);
            IFOK(s, natsCrypto_MLDSASign(natsKeys_MLDSAParam(seed.alg), seed.seed, context, contextLen, input, inputLen,
                                         false, sig, sigMax, sigLen));
            break;
    }
    // An algorithm the switch does not handle must not pass as signed.
    if ((s == NATS_OK) && (*sigLen == 0))
        s = nats_setError(NATS_ERR, "cannot sign with key algorithm %d", (int) seed.alg);

    natsCrypto_Clear((void*) &seed, (int) sizeof(seed));

    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsKeys_SignAlloc(const char *encodedSeed,
                   const unsigned char *context, int contextLen,
                   const unsigned char *input, int inputLen,
                   unsigned char **sig, int *sigLen)
{
    natsStatus      s;
    unsigned char   buf[NATS_CRYPTO_MAX_SIGN_BYTES];
    unsigned char   *out = NULL;
    int             len  = 0;

    s = natsKeys_Sign(encodedSeed, context, contextLen, input, inputLen, buf, (int) sizeof(buf), &len);
    if ((s == NATS_OK) && ((out = (unsigned char*) NATS_MALLOC(len)) == NULL))
        s = nats_setDefaultError(NATS_NO_MEMORY);
    if (s == NATS_OK)
    {
        memcpy(out, buf, len);
        *sig    = out;
        *sigLen = len;
    }
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsKeys_SignNonce(const char *encodedSeed, const char *nonce, unsigned char **sig, int *sigLen)
{
    natsStatus  s;
    bool        pq = natsKeys_IsPQSeed(encodedSeed);

    s = natsKeys_SignAlloc(encodedSeed,
                           (pq ? (const unsigned char*) NKEYS_CLIENT_NONCE_CONTEXT : NULL),
                           (pq ? (int) sizeof(NKEYS_CLIENT_NONCE_CONTEXT) - 1 : 0),
                           (const unsigned char*) nonce, (nonce == NULL ? 0 : (int) strlen(nonce)),
                           sig, sigLen);
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsKeys_PublicKey(const char *encodedSeed, char **pubKey)
{
    natsStatus      s;
    natsKeySeed     seed;
    unsigned char   raw[NKEYS_PQ_PUBKEY_HDR + NATS_CRYPTO_MLDSA_MAX_PUBKEY_BYTES + 2];
    int             len = 0;
    uint16_t        crc;

    if (pubKey == NULL)
        return nats_setDefaultError(NATS_INVALID_ARG);

    *pubKey = NULL;

    s = natsKeys_DecodeSeed(encodedSeed, &seed);
    if (s != NATS_OK)
        return NATS_UPDATE_ERR_STACK(s);

    memcpy(raw, seed.pubHdr, seed.pubHdrLen);
    switch (seed.alg)
    {
        case natsKeyAlg_Ed25519:
            s = natsCrypto_PublicKey(seed.seed, raw + seed.pubHdrLen);
            len = NATS_CRYPTO_PUBLIC_BYTES;
            break;
        case natsKeyAlg_X25519:
        case natsKeyAlg_XWingMLDSA44:
            s = nats_setError(NATS_ERR, "%s", NKEYS_CURVE_SEED_CANNOT_SIGN);
            break;
        case natsKeyAlg_MLDSA44:
        case natsKeyAlg_MLDSA65:
        case natsKeyAlg_MLDSA87:
            s = natsCrypto_MLDSAPublicKey(natsKeys_MLDSAParam(seed.alg), seed.seed,
                                          raw + seed.pubHdrLen,
                                          NATS_CRYPTO_MLDSA_MAX_PUBKEY_BYTES, &len);
            break;
    }
    len += seed.pubHdrLen;
    natsCrypto_Clear((void*) &seed, (int) sizeof(seed));

    if (s == NATS_OK)
    {
        crc = nats_CRC16_Compute(raw, len);
        raw[len++] = (unsigned char) crc;
        raw[len++] = (unsigned char) (crc >> 8);
        s = nats_Base32_EncodeString(raw, len, pubKey);
    }
    return NATS_UPDATE_ERR_STACK(s);
}

static natsStatus
_checkSignArgs(const char *encodedSeed, unsigned char **signature, int *signatureLength)
{
    if (nats_IsStringEmpty(encodedSeed))
        return nats_setError(NATS_INVALID_ARG, "%s", "seed cannot be empty");

    if ((signature == NULL) || (signatureLength == NULL))
        return nats_setError(NATS_INVALID_ARG, "%s", "signature and/or signatureLength cannot be NULL");

    return NATS_OK;
}

natsStatus
nats_Sign(const char    *encodedSeed,
          const char    *input,
          unsigned char **signature,
          int           *signatureLength)
{
    natsStatus s;

    s = _checkSignArgs(encodedSeed, signature, signatureLength);
    if ((s == NATS_OK) && nats_IsStringEmpty(input))
        s = nats_setError(NATS_INVALID_ARG, "%s", "input cannot be empty");
    IFOK(s, natsKeys_SignNonce(encodedSeed, input, signature, signatureLength));
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
nats_SignWithContext(const char             *encodedSeed,
                     const unsigned char    *context,
                     int                    contextLen,
                     const unsigned char    *input,
                     int                    inputLen,
                     unsigned char          **signature,
                     int                    *signatureLength)
{
    natsStatus s;

    s = _checkSignArgs(encodedSeed, signature, signatureLength);
    IFOK(s, natsKeys_SignAlloc(encodedSeed, context, contextLen, input, inputLen,
                               signature, signatureLength));
    return NATS_UPDATE_ERR_STACK(s);
}
