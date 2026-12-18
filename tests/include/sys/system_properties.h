#ifndef OPWRP_HOST_SYSTEM_PROPERTIES_H
#define OPWRP_HOST_SYSTEM_PROPERTIES_H

static inline int __system_property_set(const char *key, const char *value) {
    (void)key;
    (void)value;
    return 0;
}

#endif
