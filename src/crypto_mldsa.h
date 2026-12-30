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

#ifndef CRYPTO_MLDSA_H_
#define CRYPTO_MLDSA_H_

#include "crypto.h"

// ML-DSA backend, called only by the natsCrypto_MLDSA* functions, which have
// already checked the arguments (except that `sigLen` given to _verify may be
// any size). Implemented in crypto_mldsa_openssl.c with NATS_HAS_PQ_NKEYS,
// otherwise by stubs in crypto_mldsa.c.

bool
natsMLDSABackend_available(void);

natsStatus
natsMLDSABackend_publicKey(natsMLDSAParam param,
                           const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                           unsigned char *pubKey, int pubKeyLen);

natsStatus
natsMLDSABackend_sign(natsMLDSAParam param,
                      const unsigned char seed[NATS_CRYPTO_MLDSA_SEED_BYTES],
                      const unsigned char *context, int contextLen,
                      const unsigned char *input, int inputLen,
                      bool deterministic,
                      unsigned char *sig, int sigLen);

natsStatus
natsMLDSABackend_verify(natsMLDSAParam param,
                        const unsigned char *pubKey, int pubKeyLen,
                        const unsigned char *context, int contextLen,
                        const unsigned char *input, int inputLen,
                        const unsigned char *sig, int sigLen,
                        bool *valid);

#endif /* CRYPTO_MLDSA_H_ */
