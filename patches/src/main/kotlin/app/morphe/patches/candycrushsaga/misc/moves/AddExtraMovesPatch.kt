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
    description = "Starts every level with 105 extra moves, added with a +105 popup. Unlocks all levels locally (no server sync).",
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
