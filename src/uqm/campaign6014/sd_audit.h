#ifndef CAMPAIGN6014_SD_AUDIT_H
#define CAMPAIGN6014_SD_AUDIT_H

/*
 * Runtime half of the HD content audit (tools/audit-hd-content.py).
 *
 * The assembler writes `p6014-sd-audit.txt` into the assembled content root
 * listing every resource id whose campaign art is SD-sized while an HD mode
 * is active. This hook logs a warning the first time such a resource is
 * loaded, so a regression is visible in the campaign log instead of only by
 * eye. It never blocks or replaces a load.
 *
 * Campaign-only: classic builds do not compile this file.
 */

#if defined(__cplusplus)
extern "C" {
#endif

/* Called from LoadGraphicInstance() for every RESOURCE id that is loaded. */
void p6014_sd_audit_check (const char *res_id);

#if defined(__cplusplus)
}
#endif

#endif /* CAMPAIGN6014_SD_AUDIT_H */
