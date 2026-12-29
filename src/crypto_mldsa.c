// Copyright 2026 The NATS Authors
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
#include "crypto_mldsa.h"

typedef struct
{
    natsMLDSAParam  param;
    int             pubKeyLen;
    int             sigLen;

} _mldsaSizes;

static const _mldsaSizes _sizes[] = {
    {natsMLDSA_44, 1312, 2420},
    {natsMLDSA_65, 1952, 3309},
    {natsMLDSA_87, NATS_CRYPTO_MLDSA_MAX_PUBKEY_BYTES, NATS_CRYPTO_MLDSA_MAX_SIGN_BYTES},
};

static const _mldsaSizes*
_getSizes(natsMLDSAParam param)
{
    int i;

    for (i = 0; i < (int) (sizeof(_sizes) / sizeof(_sizes[0])); i++)
    {
        if (_sizes[i].param == param)
            return &_sizes[i];
    }
    return NULL;
}

bool
natsCrypto_MLDSAAvailable(void)
{
    return natsMLDSABackend_available();
}

int
natsCrypto_MLDSAPublicKeyLen(natsMLDSAParam param)
{
    const _mldsaSizes *sz = _getSizes(param);
    return (sz == NULL ? 0 : sz->pubKeyLen);
}

int
natsCrypto_MLDSASignatureLen(natsMLDSAParam param)
{
    const _mldsaSizes *sz = _getSizes(param);
    return (sz == NULL ? 0 : sz->sigLen);
}

static natsStatus
_checkParam(natsMLDSAParam param, const _mldsaSizes **sz)
{
    *sz = _getSizes(param);
    if (*sz == NULL)
        return nats_setError(NATS_INVALID_ARG, "invalid ML-DSA parameter set: %d", (int) param);
    return NATS_OK;
}

// Length must be >= 0, and `buf` non-NULL if length > 0.
static natsStatus
_checkBuf(const unsigned char *buf, int bufLen)
{
    if ((bufLen < 0) || ((bufLen > 0) && (buf == NULL)))
        return nats_setDefaultError(NATS_INVALID_ARG);
    return NATS_OK;
}

natsStatus
natsCrypto_CheckContext(const unsigned char *context, int contextLen)
{
    natsStatus s = _checkBuf(context, contextLen);

    if ((s == NATS_OK) && (contextLen > NATS_CRYPTO_MAX_CONTEXT_BYTES))
        s = nats_setError(NATS_INVALID_ARG, "signature context is %d bytes, the maximum is %d",
                          contextLen, NATS_CRYPTO_MAX_CONTEXT_BYTES);
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsCrypto_MLDSAPublicKey(natsMLDSAParam param,
                          const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                          unsigned char *pubKey, int pubKeyMax, int *pubKeyLen)
{
    natsStatus          s;
    const _mldsaSizes   *sz = NULL;

    if ((seed == NULL) || (pubKey == NULL) || (pubKeyLen == NULL))
        return nats_setDefaultError(NATS_INVALID_ARG);

    s = _checkParam(param, &sz);
    if ((s == NATS_OK) && (pubKeyMax < sz->pubKeyLen))
        s = nats_setError(NATS_INSUFFICIENT_BUFFER, "ML-DSA-%d public key needs %d bytes, buffer has %d",
                          (int) param, sz->pubKeyLen, pubKeyMax);
    IFOK(s, natsMLDSABackend_publicKey(param, seed, pubKey, sz->pubKeyLen));
    if (s == NATS_OK)
        *pubKeyLen = sz->pubKeyLen;

    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsCrypto_MLDSASign(natsMLDSAParam param,
                     const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                     const unsigned char *context, int contextLen,
                     const unsigned char *input, int inputLen,
                     bool deterministic,
                     unsigned char *sig, int sigMax, int *sigLen)
{
    natsStatus          s;
    const _mldsaSizes   *sz = NULL;

    if ((seed == NULL) || (sig == NULL) || (sigLen == NULL))
        return nats_setDefaultError(NATS_INVALID_ARG);

    s = _checkParam(param, &sz);
    IFOK(s, natsCrypto_CheckContext(context, contextLen));
    IFOK(s, _checkBuf(input, inputLen));
    if ((s == NATS_OK) && (sigMax < sz->sigLen))
    {
        *sigLen = sz->sigLen;
        s = nats_setError(NATS_INSUFFICIENT_BUFFER, "ML-DSA-%d signature needs %d bytes, buffer has %d",
                          (int) param, sz->sigLen, sigMax);
    }
    IFOK(s, natsMLDSABackend_sign(param, seed, context, contextLen, input, inputLen,
                                  deterministic, sig, sz->sigLen));
    if (s == NATS_OK)
        *sigLen = sz->sigLen;

    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsCrypto_MLDSAVerify(natsMLDSAParam param,
                       const unsigned char *pubKey, int pubKeyLen,
                       const unsigned char *context, int contextLen,
                       const unsigned char *input, int inputLen,
                       const unsigned char *sig, int sigLen,
                       bool *valid)
{
    natsStatus          s;
    const _mldsaSizes   *sz = NULL;

    if ((pubKey == NULL) || (valid == NULL))
        return nats_setDefaultError(NATS_INVALID_ARG);

    *valid = false;

    s = _checkParam(param, &sz);
    IFOK(s, natsCrypto_CheckContext(context, contextLen));
    IFOK(s, _checkBuf(input, inputLen));
    IFOK(s, _checkBuf(sig, sigLen));
    if ((s == NATS_OK) && (pubKeyLen != sz->pubKeyLen))
        s = nats_setError(NATS_INVALID_ARG, "ML-DSA-%d public key must be %d bytes, got %d",
                          (int) param, sz->pubKeyLen, pubKeyLen);
    IFOK(s, natsMLDSABackend_verify(param, pubKey, pubKeyLen, context, contextLen,
                                    input, inputLen, sig, sigLen, valid));

    return NATS_UPDATE_ERR_STACK(s);
}

#if !defined(NATS_HAS_PQ_NKEYS)

// Stub backend for builds without post-quantum support.

static natsStatus
_noSupport(void)
{
    return nats_setError(NATS_ILLEGAL_STATE, "%s", NATS_CRYPTO_NO_PQ_SUPPORT_ERR);
}

bool
natsMLDSABackend_available(void)
{
    return false;
}

natsStatus
natsMLDSABackend_publicKey(natsMLDSAParam param,
                           const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                           unsigned char *pubKey, int pubKeyLen)
{
    (void) param; (void) seed; (void) pubKey; (void) pubKeyLen;
    return _noSupport();
}

natsStatus
natsMLDSABackend_sign(natsMLDSAParam param,
                      const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                      const unsigned char *context, int contextLen,
                      const unsigned char *input, int inputLen,
                      bool deterministic,
                      unsigned char *sig, int sigLen)
{
    (void) param; (void) seed; (void) context; (void) contextLen;
    (void) input; (void) inputLen; (void) deterministic; (void) sig; (void) sigLen;
    return _noSupport();
}

natsStatus
natsMLDSABackend_verify(natsMLDSAParam param,
                        const unsigned char *pubKey, int pubKeyLen,
                        const unsigned char *context, int contextLen,
                        const unsigned char *input, int inputLen,
                        const unsigned char *sig, int sigLen,
                        bool *valid)
{
    (void) param; (void) pubKey; (void) pubKeyLen; (void) context; (void) contextLen;
    (void) input; (void) inputLen; (void) sig; (void) sigLen; (void) valid;
    return _noSupport();
}

#endif // !NATS_HAS_PQ_NKEYS
