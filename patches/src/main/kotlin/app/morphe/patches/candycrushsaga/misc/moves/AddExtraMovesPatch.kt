/*
 * Copyright (C) 2026 hxreborn
 * SPDX-License-Identifier: GPL-3.0-only
 */
package app.morphe.patches.candycrushsaga.misc.moves

import app.morphe.patcher.patch.mutableClassDefBy
import app.morphe.patcher.patch.patch
import app.morphe.patches.candycrushsaga.shared.candyCrushModifiersPatch
import app.morphe.patches.shared.compat.AppCompatibilities
import app.morphe.patches.shared.misc.requireArm64StandardInstall
import app.morphe.patches.shared.misc.smali.replaceStub

private const val MODIFIERS = "Lapp/hxreborn/extension/candycrushsaga/modifiers/GameModifiers;"

@Suppress("unused")
val addExtraMovesPatch = patch(
    name = "Add extra moves",
    description = "DIAGNOSTIC — log-only test build, no behaviour change. 105 extra moves with a +105 popup; unlocks all levels locally. Logs every unlock + booster check to Downloads/hxCandyCrush.log on the phone — play, tap a far-ahead level, launch boosters, then share the log file from the Downloads folder.",
) {
    compatibleWith(AppCompatibilities.CANDY_CRUSH_SAGA)
    availability(requireArm64StandardInstall)
    dependsOn(candyCrushModifiersPatch)

    execute {
        mutableClassDefBy(MODIFIERS).replaceStub("extraMovesEnabled", 1, """
            const/4 v0, 0x1
            return v0
        """)
    }
}
