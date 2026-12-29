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

// ML-DSA backend using OpenSSL 3.5 or later.

#include "natsp.h"
#include "crypto_mldsa.h"

#if defined(NATS_HAS_PQ_NKEYS)

#include <openssl/opensslv.h>
#include <openssl/core_names.h>
#include <openssl/params.h>

#if OPENSSL_VERSION_NUMBER < 0x30500000L
#error "NATS_HAS_PQ_NKEYS needs OpenSSL 3.5 or later"
#endif

// Passed to OpenSSL instead of a NULL, empty buffer.
static const unsigned char _empty[1] = {0};

static natsStatus
_sslError(const char *what, natsMLDSAParam param)
{
    natsStatus s = nats_setError(NATS_SSL_ERROR, "%s ML-DSA-%d: %s", what, (int) param,
                                 NATS_SSL_ERR_REASON_STRING);
    // Don't leave stale errors in the queue.
    ERR_clear_error();
    return s;
}

// Creates a key from the seed (key pair) or raw public key, per `selection`.
static natsStatus
_newKey(natsMLDSAParam param, int selection, const char *paramName,
        const unsigned char *data, int dataLen, EVP_PKEY **pkey)
{
    natsStatus      s     = NATS_OK;
    EVP_PKEY_CTX    *pctx = NULL;
    char            alg[16];
    OSSL_PARAM      params[2];

    snprintf(alg, sizeof(alg), "ML-DSA-%d", (int) param);
    pctx = EVP_PKEY_CTX_new_from_name(NULL, alg, NULL);
    if (pctx == NULL)
    {
        // The OpenSSL in use does not provide ML-DSA: report it as the stubs do.
        ERR_clear_error();
        return nats_setError(NATS_ILLEGAL_STATE, "%s", NATS_CRYPTO_NO_PQ_SUPPORT_ERR);
    }

    params[0] = OSSL_PARAM_construct_octet_string(paramName, (void*) data, (size_t) dataLen);
    params[1] = OSSL_PARAM_construct_end();

    if ((EVP_PKEY_fromdata_init(pctx) <= 0)
        || (EVP_PKEY_fromdata(pctx, pkey, selection, params) <= 0))
    {
        s = _sslError("unable to create key for", param);
    }
    EVP_PKEY_CTX_free(pctx);
    return NATS_UPDATE_ERR_STACK(s);
}

// Initializes a one-shot sign or verify with `pkey` under `context`.
static natsStatus
_startDigest(natsMLDSAParam param, EVP_PKEY *pkey, bool forSign,
             const unsigned char *context, int contextLen, bool deterministic,
             EVP_MD_CTX **mctx)
{
    int         det = (deterministic ? 1 : 0);
    int         n   = 0;
    int         rc;
    OSSL_PARAM  params[3];
    EVP_MD_CTX *ctx = NULL;

    if (contextLen > 0)
        params[n++] = OSSL_PARAM_construct_octet_string(OSSL_SIGNATURE_PARAM_CONTEXT_STRING,
                                                        (void*) context, (size_t) contextLen);
    if (forSign)
        params[n++] = OSSL_PARAM_construct_int(OSSL_SIGNATURE_PARAM_DETERMINISTIC, &det);
    params[n] = OSSL_PARAM_construct_end();

    ctx = EVP_MD_CTX_new();
    if (ctx == NULL)
        return nats_setDefaultError(NATS_NO_MEMORY);

    if (forSign)
        rc = EVP_DigestSignInit_ex(ctx, NULL, NULL, NULL, NULL, pkey, params);
    else
        rc = EVP_DigestVerifyInit_ex(ctx, NULL, NULL, NULL, NULL, pkey, params);
    if (rc <= 0)
    {
        EVP_MD_CTX_free(ctx);
        return _sslError((forSign ? "unable to start signing with" : "unable to start verifying with"), param);
    }

    *mctx = ctx;
    return NATS_OK;
}

// The library may run with an older libcrypto than it was built with, or one
// without ML-DSA, so ask the one in use.
bool
natsMLDSABackend_available(void)
{
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_from_name(NULL, "ML-DSA-44", NULL);

    if (pctx == NULL)
    {
        ERR_clear_error();
        return false;
    }
    EVP_PKEY_CTX_free(pctx);
    return true;
}

natsStatus
natsMLDSABackend_publicKey(natsMLDSAParam param,
                           const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                           unsigned char *pubKey, int pubKeyLen)
{
    natsStatus  s;
    EVP_PKEY    *pkey  = NULL;
    size_t      outLen = 0;

    s = _newKey(param, EVP_PKEY_KEYPAIR, OSSL_PKEY_PARAM_ML_DSA_SEED,
                seed, NATS_CRYPTO_MLDSA_SEED_BYTES, &pkey);
    if ((s == NATS_OK)
        && ((EVP_PKEY_get_octet_string_param(pkey, OSSL_PKEY_PARAM_PUB_KEY,
                                             pubKey, (size_t) pubKeyLen, &outLen) <= 0)
            || (outLen != (size_t) pubKeyLen)))
    {
        s = _sslError("unable to get public key of", param);
    }
    // Also clears the private key.
    EVP_PKEY_free(pkey);
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsMLDSABackend_sign(natsMLDSAParam param,
                      const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                      const unsigned char *context, int contextLen,
                      const unsigned char *input, int inputLen,
                      bool deterministic,
                      unsigned char *sig, int sigLen)
{
    natsStatus  s;
    EVP_PKEY    *pkey  = NULL;
    EVP_MD_CTX  *mctx  = NULL;
    size_t      outLen = (size_t) sigLen;

    s = _newKey(param, EVP_PKEY_KEYPAIR, OSSL_PKEY_PARAM_ML_DSA_SEED,
                seed, NATS_CRYPTO_MLDSA_SEED_BYTES, &pkey);
    IFOK(s, _startDigest(param, pkey, true, context, contextLen, deterministic, &mctx));
    if ((s == NATS_OK)
        && ((EVP_DigestSign(mctx, sig, &outLen, (input == NULL ? _empty : input), (size_t) inputLen) <= 0)
            || (outLen != (size_t) sigLen)))
    {
        s = _sslError("unable to sign with", param);
    }

    EVP_MD_CTX_free(mctx);
    // Also clears the private key.
    EVP_PKEY_free(pkey);
    return NATS_UPDATE_ERR_STACK(s);
}

natsStatus
natsMLDSABackend_verify(natsMLDSAParam param,
                        const unsigned char *pubKey, int pubKeyLen,
                        const unsigned char *context, int contextLen,
                        const unsigned char *input, int inputLen,
                        const unsigned char *sig, int sigLen,
                        bool *valid)
{
    natsStatus  s;
    EVP_PKEY    *pkey  = NULL;
    EVP_MD_CTX  *mctx  = NULL;

    s = _newKey(param, EVP_PKEY_PUBLIC_KEY, OSSL_PKEY_PARAM_PUB_KEY,
                pubKey, pubKeyLen, &pkey);
    IFOK(s, _startDigest(param, pkey, false, context, contextLen, false, &mctx));
    if (s == NATS_OK)
    {
        // Anything but 1 (0 or an error) is an invalid signature.
        *valid = (EVP_DigestVerify(mctx, (sig == NULL ? _empty : sig), (size_t) sigLen,
                                   (input == NULL ? _empty : input), (size_t) inputLen) == 1);
        ERR_clear_error();
    }

    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return NATS_UPDATE_ERR_STACK(s);
}

#endif // NATS_HAS_PQ_NKEYS
