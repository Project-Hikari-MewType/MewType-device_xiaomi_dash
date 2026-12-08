/*
 * SPDX-FileCopyrightText: The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

package com.xiaomi.settings.touch

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.database.Cursor
import android.net.Uri
import android.os.Bundle
import android.os.UserHandle
import android.provider.Settings
import android.util.Log

/**
 * Exposes forced HTSR as a pure inline switch (Settings Injection v2).
 *
 * This is a [ProviderTile], not an [android.app.Activity] tile, so the
 * dashboard renders a plain [androidx.preference.SwitchPreferenceCompat]
 * with no chevron or divider — like the neighboring toggles. The wire
 * protocol mirrors AOSP SettingsLib (getEntryData / isChecked /
 * onCheckedChanged) by hand so no SettingsLib drawer dependency is needed.
 *
 * Persistence across reboot and screen-off is always on (no toggle):
 * [TouchReportRateService] restores on boot and screen-on.
 */
class HtsrSwitchProvider : ContentProvider() {

    override fun onCreate(): Boolean = true

    override fun call(method: String, arg: String?, extras: Bundle?): Bundle? {
        // Settings' DashboardFeatureProviderImpl dereferences the
        // onCheckedChanged/isChecked result without a null check
        // (bundle.getBoolean on the return). A null return — e.g. a flip
        // landing while our persistent process restarts — crashes
        // com.android.settings and kicks the user back to the top level.
        // Those two methods therefore never return null; failure is
        // signaled via set_checked_error instead.
        if (method == METHOD_ON_CHECKED_CHANGED || method == METHOD_IS_CHECKED) {
            val ctx = context ?: return checkedError()
            val key = extras?.getString(KEY_HINT)
            if (!key.isNullOrEmpty() && key != ENTRY_KEY) return checkedError()
            return when (method) {
                METHOD_IS_CHECKED ->
                    Bundle().apply { putBoolean(EXTRA_CHECKED, isForced(ctx)) }
                else -> {
                    val ok =
                        runCatching {
                            applyFlip(ctx, extras?.getBoolean(EXTRA_CHECKED) ?: !isForced(ctx))
                        }.onFailure { e -> Log.w(TAG, 'flip failed', e) }.isSuccess
                    Bundle().apply { putBoolean(EXTRA_ERROR, !ok) }
                }
            }
        }
        val ctx = context ?: return null
        // Settings omits the keyhint on the list call; keyed calls carry it.
        val key = extras?.getString(KEY_HINT)
        if (!key.isNullOrEmpty() && key != ENTRY_KEY) return null
        return when (method) {
            METHOD_GET_ENTRY_DATA ->
                if (key.isNullOrEmpty()) {
                    Bundle().apply {
                        putParcelableArrayList(EXTRA_ENTRY_DATA, arrayListOf(entryBundle(ctx)))
                    }
                } else {
                    entryBundle(ctx)
                }
            // Legacy fallback, kept since TileUtils queries it when
            // getEntryData returns null.
            METHOD_GET_SWITCH_DATA ->
                if (key.isNullOrEmpty()) {
                    Bundle().apply {
                        putParcelableArrayList(EXTRA_SWITCH_DATA, arrayListOf(entryBundle(ctx)))
                    }
                } else {
                    entryBundle(ctx)
                }
            else -> null
        }
    }

    private fun entryBundle(ctx: Context): Bundle =
        Bundle().apply {
            putString(EXTRA_CATEGORY, CATEGORY_DISPLAY)
            putInt(META_ORDER, ORDER)
            putString(KEY_HINT, ENTRY_KEY)
            putInt(META_TITLE, com.xiaomi.settings.R.string.touch_title)
            putInt(META_SUMMARY, com.xiaomi.settings.R.string.touch_row_summary)
            putString(META_SWITCH_URI, BASE_URI.toString())
        }

    private fun applyFlip(ctx: Context, checked: Boolean) {
        if (DEBUG) Log.d(TAG, "flip: \$checked")
        Settings.System.putIntForUser(
            ctx.contentResolver,
            TouchReportRateService.SETTING_KEY,
            if (checked) 1 else 0,
            UserHandle.USER_CURRENT,
        )
        // User just flipped the switch — apply immediately.
        TouchReportRateService.applyReportRate(ctx)
    }

    private fun notifyChanged(ctx: Context) {
        // Dedupe: avoid notifying when the state comes from a direct flip,
        // since the setting change already triggers the observer + applyReportRate.
        // Notify only when entry data changes (e.g. from the Settings page).
        lastNotifiedChecked = null
    }
