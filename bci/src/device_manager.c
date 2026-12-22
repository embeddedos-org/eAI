// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include "eai_bci/device_manager.h"
#include "eai/log.h"
#include <string.h>

static int dev_mgr_clamped_count(const eai_bci_device_mgr_t *mgr)
{
    int n = mgr->count;
    if (n < 0 || n > EAI_BCI_DEVICE_MAX) {
        int clamped = (n < 0) ? 0 : EAI_BCI_DEVICE_MAX;
        EAI_LOG_WARN("bci", "BCI device manager: corrupted count %d clamped to %d",
                     n, clamped);
        return clamped;
    }
    return n;
}

static bool dev_mgr_valid(const eai_bci_device_mgr_t *mgr)
{
    return mgr && mgr->count >= 0 && mgr->count <= EAI_BCI_DEVICE_MAX;
}

eai_status_t eai_bci_dev_mgr_init(eai_bci_device_mgr_t *mgr)
{
    if (!mgr) return EAI_ERR_INVALID;
    memset(mgr, 0, sizeof(*mgr));
    return EAI_OK;
}

eai_status_t eai_bci_dev_mgr_add(eai_bci_device_mgr_t *mgr, const char *name,
                                  const eai_bci_device_ops_t *ops,
                                  const eai_kv_t *params, int param_count)
{
    if (!dev_mgr_valid(mgr) || !name || name[0] == '\0' || !ops)
        return EAI_ERR_INVALID;
    if (strlen(name) >= EAI_BCI_DEV_NAME_MAX)
        return EAI_ERR_INVALID;
    if (mgr->count >= EAI_BCI_DEVICE_MAX) return EAI_ERR_NOMEM;

    for (int i = 0; i < mgr->count; i++) {
        if (strcmp(mgr->devices[i].name, name) == 0)
            return EAI_ERR_INVALID;
        if (mgr->devices[i].device.ops == ops) {
            EAI_LOG_WARN("bci", "BCI device manager: ops '%s' already registered; drivers with shared static context may overwrite state",
                         ops->name ? ops->name : "?");
        }
    }

    eai_bci_device_entry_t *entry = &mgr->devices[mgr->count];
    eai_bci_device_t dev;
    memset(&dev, 0, sizeof(dev));
    eai_status_t st = eai_bci_device_init(&dev, ops, params, param_count);
    if (st != EAI_OK) {
        if (ops->shutdown) ops->shutdown(&dev);
        return st;
    }

    memset(entry, 0, sizeof(*entry));
    strncpy(entry->name, name, EAI_BCI_DEV_NAME_MAX - 1);
    entry->name[EAI_BCI_DEV_NAME_MAX - 1] = '\0';
    entry->device = dev;
    entry->active = false;

    mgr->count++;
    EAI_LOG_INFO("bci", "BCI device manager: added '%s' (%s)",
                 entry->name, ops->name ? ops->name : "?");
    return EAI_OK;
}

eai_status_t eai_bci_dev_mgr_remove(eai_bci_device_mgr_t *mgr, const char *name)
{
    if (!dev_mgr_valid(mgr) || !name) return EAI_ERR_INVALID;

    for (int i = 0; i < mgr->count; i++) {
        if (strcmp(mgr->devices[i].name, name) == 0) {
            if (mgr->devices[i].active)
                eai_bci_device_stop(&mgr->devices[i].device);
            eai_bci_device_shutdown(&mgr->devices[i].device);

            if (i < mgr->count - 1) {
                memmove(&mgr->devices[i], &mgr->devices[i + 1],
                        (size_t)(mgr->count - i - 1) * sizeof(eai_bci_device_entry_t));
            }
            mgr->count--;
            return EAI_OK;
        }
    }
    return EAI_ERR_NOT_FOUND;
}

eai_bci_device_t *eai_bci_dev_mgr_find(eai_bci_device_mgr_t *mgr, const char *name)
{
    if (!dev_mgr_valid(mgr) || !name) return NULL;
    for (int i = 0; i < mgr->count; i++) {
        if (strcmp(mgr->devices[i].name, name) == 0)
            return &mgr->devices[i].device;
    }
    return NULL;
}

eai_status_t eai_bci_dev_mgr_start_all(eai_bci_device_mgr_t *mgr)
{
    if (!dev_mgr_valid(mgr)) return EAI_ERR_INVALID;
    for (int i = 0; i < mgr->count; i++) {
        eai_status_t st = eai_bci_device_start(&mgr->devices[i].device);
        if (st == EAI_OK)
            mgr->devices[i].active = true;
        else
            EAI_LOG_WARN("bci", "BCI device '%s' failed to start: %s",
                         mgr->devices[i].name, eai_status_str(st));
    }
    return EAI_OK;
}

eai_status_t eai_bci_dev_mgr_stop_all(eai_bci_device_mgr_t *mgr)
{
    if (!mgr) return EAI_ERR_INVALID;
    int n = dev_mgr_clamped_count(mgr);
    for (int i = 0; i < n; i++) {
        if (mgr->devices[i].active) {
            eai_bci_device_stop(&mgr->devices[i].device);
            mgr->devices[i].active = false;
        }
    }
    return EAI_OK;
}

void eai_bci_dev_mgr_shutdown(eai_bci_device_mgr_t *mgr)
{
    if (!mgr) return;
    int n = dev_mgr_clamped_count(mgr);
    eai_bci_dev_mgr_stop_all(mgr);
    for (int i = 0; i < n; i++) {
        eai_bci_device_shutdown(&mgr->devices[i].device);
    }
    mgr->count = 0;
}

int eai_bci_dev_mgr_count(const eai_bci_device_mgr_t *mgr)
{
    return dev_mgr_valid(mgr) ? mgr->count : 0;
}
