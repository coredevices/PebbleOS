/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include <mbedtls/aes.h>
#include <mbedtls/bignum.h>
#include <mbedtls/ecp.h>
#include <mbedtls/md5.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>

// clang-format off
#include "includes.h"

#include "common.h"
#include "crypto/aes.h"
#include "crypto/crypto.h"
#include "crypto/dh_groups.h"
#include "crypto/md5.h"
#include "crypto/sha1.h"
#include "crypto/sha256.h"
#include "crypto/sha384.h"
#include "crypto/sha512.h"
// clang-format on

int md5_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_md5_context ctx;
  int ret;

  mbedtls_md5_init(&ctx);
  ret = mbedtls_md5_starts(&ctx);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_md5_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_md5_finish(&ctx, mac);
  }
  mbedtls_md5_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

int sha1_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_sha1_context ctx;
  int ret;

  mbedtls_sha1_init(&ctx);
  ret = mbedtls_sha1_starts(&ctx);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_sha1_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_sha1_finish(&ctx, mac);
  }
  mbedtls_sha1_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

int sha256_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  mbedtls_sha256_context ctx;
  int ret;

  mbedtls_sha256_init(&ctx);
  ret = mbedtls_sha256_starts(&ctx, 0);
  for (size_t i = 0U; ret == 0 && i < num_elem; i++) {
    ret = mbedtls_sha256_update(&ctx, addr[i], len[i]);
  }
  if (ret == 0) {
    ret = mbedtls_sha256_finish(&ctx, mac);
  }
  mbedtls_sha256_free(&ctx);

  return (ret == 0) ? 0 : -1;
}

static void *prv_aes_init(const u8 *key, size_t len, bool encrypt) {
  mbedtls_aes_context *ctx = os_malloc(sizeof(*ctx));
  int ret;

  if (ctx == NULL) {
    return NULL;
  }

  mbedtls_aes_init(ctx);
  ret = encrypt ? mbedtls_aes_setkey_enc(ctx, key, (unsigned int)len * 8U)
                : mbedtls_aes_setkey_dec(ctx, key, (unsigned int)len * 8U);
  if (ret != 0) {
    mbedtls_aes_free(ctx);
    os_free(ctx);
    return NULL;
  }

  return ctx;
}

static void prv_aes_deinit(void *ctx) {
  mbedtls_aes_free(ctx);
  os_free(ctx);
}

void *aes_encrypt_init(const u8 *key, size_t len) {
  return prv_aes_init(key, len, true);
}

int aes_encrypt(void *ctx, const u8 *plain, u8 *crypt) {
  return (mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_ENCRYPT, plain, crypt) == 0) ? 0 : -1;
}

void aes_encrypt_deinit(void *ctx) {
  prv_aes_deinit(ctx);
}

void *aes_decrypt_init(const u8 *key, size_t len) {
  return prv_aes_init(key, len, false);
}

int aes_decrypt(void *ctx, const u8 *crypt, u8 *plain) {
  return (mbedtls_aes_crypt_ecb(ctx, MBEDTLS_AES_DECRYPT, crypt, plain) == 0) ? 0 : -1;
}

void aes_decrypt_deinit(void *ctx) {
  prv_aes_deinit(ctx);
}

// Only for the larger groups, which crypto_ec_init() does not offer
int sha384_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  return -1;
}

int sha512_vector(size_t num_elem, const u8 *addr[], const size_t *len, u8 *mac) {
  return -1;
}

int crypto_get_random(void *buf, size_t len) {
  return os_get_random(buf, len);
}

// SAE and OWE on the one group there is, P-256
#define GROUP_P256 19

struct crypto_ec {
  mbedtls_ecp_group grp;
  // The curve's a, which the group leaves out for being -3
  mbedtls_mpi a;
};

struct crypto_ecdh {
  struct crypto_ec *ec;
  mbedtls_mpi d;
  mbedtls_ecp_point q;
};

#define MPI(x)    ((mbedtls_mpi *)(x))
#define CMPI(x)   ((const mbedtls_mpi *)(x))
#define POINT(x)  ((mbedtls_ecp_point *)(x))
#define CPOINT(x) ((const mbedtls_ecp_point *)(x))
#define BN(x)     ((struct crypto_bignum *)(x))
#define RET(x)    (((x) == 0) ? 0 : -1)

static int prv_rng(void *ctx, unsigned char *buf, size_t len) {
  return (os_get_random(buf, len) == 0) ? 0 : MBEDTLS_ERR_MPI_BAD_INPUT_DATA;
}

const struct dh_group *dh_groups_get(int id) {
  return NULL;
}

struct crypto_bignum *crypto_bignum_init(void) {
  mbedtls_mpi *n = os_malloc(sizeof(*n));

  if (n != NULL) {
    mbedtls_mpi_init(n);
  }

  return BN(n);
}

struct crypto_bignum *crypto_bignum_init_set(const u8 *buf, size_t len) {
  struct crypto_bignum *n = crypto_bignum_init();

  if (n != NULL && mbedtls_mpi_read_binary(MPI(n), buf, len) != 0) {
    crypto_bignum_deinit(n, 0);
    return NULL;
  }

  return n;
}

struct crypto_bignum *crypto_bignum_init_uint(unsigned int val) {
  struct crypto_bignum *n = crypto_bignum_init();

  if (n != NULL && mbedtls_mpi_lset(MPI(n), (mbedtls_mpi_sint)val) != 0) {
    crypto_bignum_deinit(n, 0);
    return NULL;
  }

  return n;
}

void crypto_bignum_deinit(struct crypto_bignum *n, int clear) {
  if (n == NULL) {
    return;
  }

  // Freeing zeroes the limbs
  mbedtls_mpi_free(MPI(n));
  os_free(n);
}

int crypto_bignum_to_bin(const struct crypto_bignum *a, u8 *buf, size_t buflen, size_t padlen) {
  const size_t size = mbedtls_mpi_size(CMPI(a));
  const size_t len = (padlen > size) ? padlen : size;

  if (len > buflen || mbedtls_mpi_write_binary(CMPI(a), buf, len) != 0) {
    return -1;
  }

  return (int)len;
}

int crypto_bignum_rand(struct crypto_bignum *r, const struct crypto_bignum *m) {
  return RET(mbedtls_mpi_random(MPI(r), 0, CMPI(m), prv_rng, NULL));
}

int crypto_bignum_add(const struct crypto_bignum *a, const struct crypto_bignum *b,
                      struct crypto_bignum *c) {
  return RET(mbedtls_mpi_add_mpi(MPI(c), CMPI(a), CMPI(b)));
}

int crypto_bignum_mod(const struct crypto_bignum *a, const struct crypto_bignum *b,
                      struct crypto_bignum *c) {
  return RET(mbedtls_mpi_mod_mpi(MPI(c), CMPI(a), CMPI(b)));
}

// The result may be the exponent, which the library does not take
int crypto_bignum_exptmod(const struct crypto_bignum *a, const struct crypto_bignum *b,
                          const struct crypto_bignum *c, struct crypto_bignum *d) {
  mbedtls_mpi t;
  int ret;

  mbedtls_mpi_init(&t);
  ret = mbedtls_mpi_exp_mod(&t, CMPI(a), CMPI(b), CMPI(c), NULL);
  if (ret == 0) {
    ret = mbedtls_mpi_copy(MPI(d), &t);
  }
  mbedtls_mpi_free(&t);

  return RET(ret);
}

int crypto_bignum_inverse(const struct crypto_bignum *a, const struct crypto_bignum *b,
                          struct crypto_bignum *c) {
  return RET(mbedtls_mpi_inv_mod(MPI(c), CMPI(a), CMPI(b)));
}

int crypto_bignum_sub(const struct crypto_bignum *a, const struct crypto_bignum *b,
                      struct crypto_bignum *c) {
  return RET(mbedtls_mpi_sub_mpi(MPI(c), CMPI(a), CMPI(b)));
}

int crypto_bignum_div(const struct crypto_bignum *a, const struct crypto_bignum *b,
                      struct crypto_bignum *c) {
  return RET(mbedtls_mpi_div_mpi(MPI(c), NULL, CMPI(a), CMPI(b)));
}

int crypto_bignum_addmod(const struct crypto_bignum *a, const struct crypto_bignum *b,
                         const struct crypto_bignum *c, struct crypto_bignum *d) {
  mbedtls_mpi t;
  int ret;

  mbedtls_mpi_init(&t);
  ret = mbedtls_mpi_add_mpi(&t, CMPI(a), CMPI(b));
  if (ret == 0) {
    ret = mbedtls_mpi_mod_mpi(MPI(d), &t, CMPI(c));
  }
  mbedtls_mpi_free(&t);

  return RET(ret);
}

int crypto_bignum_mulmod(const struct crypto_bignum *a, const struct crypto_bignum *b,
                         const struct crypto_bignum *c, struct crypto_bignum *d) {
  mbedtls_mpi t;
  int ret;

  mbedtls_mpi_init(&t);
  ret = mbedtls_mpi_mul_mpi(&t, CMPI(a), CMPI(b));
  if (ret == 0) {
    ret = mbedtls_mpi_mod_mpi(MPI(d), &t, CMPI(c));
  }
  mbedtls_mpi_free(&t);

  return RET(ret);
}

int crypto_bignum_sqrmod(const struct crypto_bignum *a, const struct crypto_bignum *b,
                         struct crypto_bignum *c) {
  return crypto_bignum_mulmod(a, a, b, c);
}

int crypto_bignum_rshift(const struct crypto_bignum *a, int n, struct crypto_bignum *r) {
  int ret = mbedtls_mpi_copy(MPI(r), CMPI(a));

  if (ret == 0) {
    ret = mbedtls_mpi_shift_r(MPI(r), (size_t)n);
  }

  return RET(ret);
}

int crypto_bignum_cmp(const struct crypto_bignum *a, const struct crypto_bignum *b) {
  return mbedtls_mpi_cmp_mpi(CMPI(a), CMPI(b));
}

int crypto_bignum_is_zero(const struct crypto_bignum *a) {
  return mbedtls_mpi_cmp_int(CMPI(a), 0) == 0;
}

int crypto_bignum_is_one(const struct crypto_bignum *a) {
  return mbedtls_mpi_cmp_int(CMPI(a), 1) == 0;
}

int crypto_bignum_is_odd(const struct crypto_bignum *a) {
  return mbedtls_mpi_get_bit(CMPI(a), 0) == 1;
}

// a^((p - 1) / 2) mod p: 1 for a square, p - 1 for none, 0 for a multiple of p
int crypto_bignum_legendre(const struct crypto_bignum *a, const struct crypto_bignum *p) {
  mbedtls_mpi e;
  mbedtls_mpi t;
  int res = -2;

  mbedtls_mpi_init(&e);
  mbedtls_mpi_init(&t);

  if (mbedtls_mpi_sub_int(&e, CMPI(p), 1) == 0 && mbedtls_mpi_shift_r(&e, 1U) == 0 &&
      mbedtls_mpi_exp_mod(&t, CMPI(a), &e, CMPI(p), NULL) == 0) {
    if (mbedtls_mpi_cmp_int(&t, 1) == 0) {
      res = 1;
    } else if (mbedtls_mpi_cmp_int(&t, 0) == 0) {
      res = 0;
    } else if (mbedtls_mpi_add_int(&t, &t, 1) == 0 && mbedtls_mpi_cmp_mpi(&t, CMPI(p)) == 0) {
      res = -1;
    }
  }

  mbedtls_mpi_free(&t);
  mbedtls_mpi_free(&e);

  return res;
}

struct crypto_ec *crypto_ec_init(int group) {
  struct crypto_ec *e;

  if (group != GROUP_P256) {
    return NULL;
  }

  e = os_zalloc(sizeof(*e));
  if (e == NULL) {
    return NULL;
  }

  mbedtls_ecp_group_init(&e->grp);
  mbedtls_mpi_init(&e->a);
  if (mbedtls_ecp_group_load(&e->grp, MBEDTLS_ECP_DP_SECP256R1) != 0 ||
      mbedtls_mpi_sub_int(&e->a, &e->grp.P, 3) != 0) {
    crypto_ec_deinit(e);
    return NULL;
  }

  return e;
}

void crypto_ec_deinit(struct crypto_ec *e) {
  if (e == NULL) {
    return;
  }

  mbedtls_mpi_free(&e->a);
  mbedtls_ecp_group_free(&e->grp);
  os_free(e);
}

size_t crypto_ec_prime_len(struct crypto_ec *e) {
  return mbedtls_mpi_size(&e->grp.P);
}

size_t crypto_ec_prime_len_bits(struct crypto_ec *e) {
  return e->grp.pbits;
}

size_t crypto_ec_order_len(struct crypto_ec *e) {
  return mbedtls_mpi_size(&e->grp.N);
}

const struct crypto_bignum *crypto_ec_get_prime(struct crypto_ec *e) {
  return BN(&e->grp.P);
}

const struct crypto_bignum *crypto_ec_get_order(struct crypto_ec *e) {
  return BN(&e->grp.N);
}

const struct crypto_bignum *crypto_ec_get_a(struct crypto_ec *e) {
  return BN(&e->a);
}

const struct crypto_bignum *crypto_ec_get_b(struct crypto_ec *e) {
  return BN(&e->grp.B);
}

const struct crypto_ec_point *crypto_ec_get_generator(struct crypto_ec *e) {
  return (const struct crypto_ec_point *)&e->grp.G;
}

struct crypto_ec_point *crypto_ec_point_init(struct crypto_ec *e) {
  mbedtls_ecp_point *p = os_malloc(sizeof(*p));

  if (p != NULL) {
    mbedtls_ecp_point_init(p);
  }

  return (struct crypto_ec_point *)p;
}

void crypto_ec_point_deinit(struct crypto_ec_point *p, int clear) {
  if (p == NULL) {
    return;
  }

  mbedtls_ecp_point_free(POINT(p));
  os_free(p);
}

int crypto_ec_point_x(struct crypto_ec *e, const struct crypto_ec_point *p,
                      struct crypto_bignum *x) {
  return RET(mbedtls_mpi_copy(MPI(x), &CPOINT(p)->X));
}

int crypto_ec_point_to_bin(struct crypto_ec *e, const struct crypto_ec_point *point, u8 *x, u8 *y) {
  const size_t len = crypto_ec_prime_len(e);

  if (mbedtls_ecp_is_zero((mbedtls_ecp_point *)CPOINT(point)) ||
      (x != NULL && mbedtls_mpi_write_binary(&CPOINT(point)->X, x, len) != 0) ||
      (y != NULL && mbedtls_mpi_write_binary(&CPOINT(point)->Y, y, len) != 0)) {
    return -1;
  }

  return 0;
}

struct crypto_ec_point *crypto_ec_point_from_bin(struct crypto_ec *e, const u8 *val) {
  const size_t len = crypto_ec_prime_len(e);
  struct crypto_ec_point *p = crypto_ec_point_init(e);

  if (p == NULL) {
    return NULL;
  }

  if (mbedtls_mpi_read_binary(&POINT(p)->X, val, len) != 0 ||
      mbedtls_mpi_read_binary(&POINT(p)->Y, &val[len], len) != 0 ||
      mbedtls_mpi_lset(&POINT(p)->Z, 1) != 0) {
    crypto_ec_point_deinit(p, 0);
    return NULL;
  }

  return p;
}

int crypto_ec_point_add(struct crypto_ec *e, const struct crypto_ec_point *a,
                        const struct crypto_ec_point *b, struct crypto_ec_point *c) {
  mbedtls_mpi one;
  int ret;

  mbedtls_mpi_init(&one);
  ret = mbedtls_mpi_lset(&one, 1);
  if (ret == 0) {
    ret = mbedtls_ecp_muladd(&e->grp, POINT(c), &one, CPOINT(a), &one, CPOINT(b));
  }
  mbedtls_mpi_free(&one);

  return RET(ret);
}

int crypto_ec_point_mul(struct crypto_ec *e, const struct crypto_ec_point *p,
                        const struct crypto_bignum *b, struct crypto_ec_point *res) {
  mbedtls_mpi m;
  int ret;

  mbedtls_mpi_init(&m);

  // A multiple of the order gives the point at infinity, which the library refuses to compute
  ret = mbedtls_mpi_mod_mpi(&m, CMPI(b), &e->grp.N);
  if (ret == 0) {
    ret = (mbedtls_mpi_cmp_int(&m, 0) == 0)
              ? mbedtls_ecp_set_zero(POINT(res))
              : mbedtls_ecp_mul(&e->grp, POINT(res), &m, CPOINT(p), prv_rng, NULL);
  }

  mbedtls_mpi_free(&m);

  return RET(ret);
}

int crypto_ec_point_invert(struct crypto_ec *e, struct crypto_ec_point *p) {
  if (mbedtls_mpi_cmp_int(&POINT(p)->Y, 0) == 0) {
    return 0;
  }

  return RET(mbedtls_mpi_sub_mpi(&POINT(p)->Y, &e->grp.P, &POINT(p)->Y));
}

// y^2 = x^3 + a * x + b mod p
static int prv_y_sqr(struct crypto_ec *e, const mbedtls_mpi *x, mbedtls_mpi *y2) {
  mbedtls_mpi t;
  int ret;

  mbedtls_mpi_init(&t);

  ret = mbedtls_mpi_mul_mpi(&t, x, x);
  if (ret == 0) {
    ret = mbedtls_mpi_mod_mpi(&t, &t, &e->grp.P);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_add_mpi(&t, &t, &e->a);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_mul_mpi(&t, &t, x);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_add_mpi(&t, &t, &e->grp.B);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_mod_mpi(y2, &t, &e->grp.P);
  }

  mbedtls_mpi_free(&t);

  return ret;
}

struct crypto_bignum *crypto_ec_point_compute_y_sqr(struct crypto_ec *e,
                                                    const struct crypto_bignum *x) {
  struct crypto_bignum *y2 = crypto_bignum_init();

  if (y2 != NULL && prv_y_sqr(e, CMPI(x), MPI(y2)) != 0) {
    crypto_bignum_deinit(y2, 0);
    return NULL;
  }

  return y2;
}

int crypto_ec_point_is_at_infinity(struct crypto_ec *e, const struct crypto_ec_point *p) {
  return mbedtls_ecp_is_zero((mbedtls_ecp_point *)CPOINT(p));
}

int crypto_ec_point_is_on_curve(struct crypto_ec *e, const struct crypto_ec_point *p) {
  return mbedtls_ecp_check_pubkey(&e->grp, CPOINT(p)) == 0;
}

int crypto_ec_point_cmp(const struct crypto_ec *e, const struct crypto_ec_point *a,
                        const struct crypto_ec_point *b) {
  return (mbedtls_ecp_point_cmp(CPOINT(a), CPOINT(b)) == 0) ? 0 : 1;
}

void crypto_ec_point_debug_print(const struct crypto_ec *e, const struct crypto_ec_point *p,
                                 const char *title) {
}

struct crypto_ecdh *crypto_ecdh_init(int group) {
  struct crypto_ecdh *ecdh = os_zalloc(sizeof(*ecdh));

  if (ecdh == NULL) {
    return NULL;
  }

  mbedtls_mpi_init(&ecdh->d);
  mbedtls_ecp_point_init(&ecdh->q);
  ecdh->ec = crypto_ec_init(group);
  if (ecdh->ec == NULL ||
      mbedtls_ecp_gen_keypair(&ecdh->ec->grp, &ecdh->d, &ecdh->q, prv_rng, NULL) != 0) {
    crypto_ecdh_deinit(ecdh);
    return NULL;
  }

  return ecdh;
}

struct wpabuf *crypto_ecdh_get_pubkey(struct crypto_ecdh *ecdh, int inc_y) {
  const size_t len = crypto_ec_prime_len(ecdh->ec);
  struct wpabuf *buf = wpabuf_alloc(inc_y ? 2U * len : len);

  if (buf == NULL) {
    return NULL;
  }

  if (crypto_ec_point_to_bin(ecdh->ec, (const struct crypto_ec_point *)&ecdh->q,
                             wpabuf_put(buf, len), inc_y ? wpabuf_put(buf, len) : NULL) != 0) {
    wpabuf_free(buf);
    return NULL;
  }

  return buf;
}

// For a prime of 3 mod 4: y = (y^2)^((p + 1) / 4), which of the two roots does not matter for
// the x coordinate of a multiple
static int prv_solve_y(struct crypto_ec *e, mbedtls_ecp_point *p) {
  mbedtls_mpi exp;
  int ret;

  mbedtls_mpi_init(&exp);

  ret = prv_y_sqr(e, &p->X, &p->Y);
  if (ret == 0) {
    ret = mbedtls_mpi_add_int(&exp, &e->grp.P, 1);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_shift_r(&exp, 2U);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_exp_mod(&p->Y, &p->Y, &exp, &e->grp.P, NULL);
  }

  mbedtls_mpi_free(&exp);

  return ret;
}

struct wpabuf *crypto_ecdh_set_peerkey(struct crypto_ecdh *ecdh, int inc_y, const u8 *key,
                                       size_t len) {
  const size_t plen = crypto_ec_prime_len(ecdh->ec);
  struct wpabuf *secret = NULL;
  mbedtls_ecp_point peer;
  mbedtls_ecp_point shared;
  int ret;

  if (len != (inc_y ? 2U * plen : plen)) {
    return NULL;
  }

  mbedtls_ecp_point_init(&peer);
  mbedtls_ecp_point_init(&shared);

  ret = mbedtls_mpi_read_binary(&peer.X, key, plen);
  if (ret == 0) {
    ret = inc_y ? mbedtls_mpi_read_binary(&peer.Y, &key[plen], plen) : prv_solve_y(ecdh->ec, &peer);
  }
  if (ret == 0) {
    ret = mbedtls_mpi_lset(&peer.Z, 1);
  }
  // Multiplying checks that the point is on the curve
  if (ret == 0) {
    ret = mbedtls_ecp_mul(&ecdh->ec->grp, &shared, &ecdh->d, &peer, prv_rng, NULL);
  }
  if (ret == 0) {
    secret = wpabuf_alloc(plen);
  }
  if (secret != NULL && mbedtls_mpi_write_binary(&shared.X, wpabuf_put(secret, plen), plen) != 0) {
    wpabuf_clear_free(secret);
    secret = NULL;
  }

  mbedtls_ecp_point_free(&shared);
  mbedtls_ecp_point_free(&peer);

  return secret;
}

void crypto_ecdh_deinit(struct crypto_ecdh *ecdh) {
  if (ecdh == NULL) {
    return;
  }

  mbedtls_ecp_point_free(&ecdh->q);
  mbedtls_mpi_free(&ecdh->d);
  crypto_ec_deinit(ecdh->ec);
  os_free(ecdh);
}

size_t crypto_ecdh_prime_len(struct crypto_ecdh *ecdh) {
  return crypto_ec_prime_len(ecdh->ec);
}
