/*
 * Copyright (C) 2026 hxreborn
 * SPDX-License-Identifier: GPL-3.0-only
 */
package app.morphe.patches

import com.android.tools.smali.dexlib2.immutable.ImmutableClassDef
import com.android.tools.smali.dexlib2.iface.reference.MethodReference
import com.android.tools.smali.dexlib2.util.MethodUtil
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

internal class ExtensionPayloadsTest {
    private val dexMagic = "dex\n".toByteArray(Charsets.ISO_8859_1).toList()

    private val forbiddenPrefixes = listOf("Lkotlin/", "Lorg/jetbrains/", "Lorg/intellij/")

    @Test
    fun `every payload is a raw dex`() {
        assertTrue(ExtensionPayloads.resourceNames.isNotEmpty())
        val notDex = ExtensionPayloads.resourceNames.filter {
            ExtensionPayloads.bytes(it).take(dexMagic.size) != dexMagic
        }

        assertEquals(emptyList(), notDex)
    }

    @Test
    fun `no class is defined in two payloads`() {
        val owners = ExtensionPayloads.resourceNames
            .flatMap { name -> ExtensionPayloads.classes(name).map { it.type to name } }
            .groupBy({ it.first }, { it.second })
            .filterValues { it.size > 1 }

        assertEquals(emptyMap(), owners)
    }

    private val restoredKotlinPrefix = "extensions/hxreborn/kotlin-"

    @Test
    fun `every payload loader has a patch that depends on it`() {
        val declared = BundlePatches.declared
        val loaders = declared.flatMap { entry ->
            BundlePatches.payloadsLoadedDirectlyBy(entry.patch).map { it to entry.patch }
        }
        val dependedOn = declared.flatMap { entry -> entry.patch.dependencies }.toSet()
        val orphans = loaders.filter { (resource, patch) ->
            patch.name == null && patch !in dependedOn
        }.map { it.first }

        assertEquals(emptyList(), orphans)
    }

    @Test
    fun `no payload defines Kotlin or annotation classes`() {
        val definitions = ExtensionPayloads.resourceNames.filterNot { it.startsWith(restoredKotlinPrefix) }.flatMap { name ->
            ExtensionPayloads.classes(name)
                .filter { classDef -> forbiddenPrefixes.any(classDef.type::startsWith) }
                .map { "$name defines ${it.type}" }
        }

        assertEquals(emptyList(), definitions)
    }

    private val moduleResources: Map<String, String> by lazy {
        File("../extensions").listFiles().orEmpty().filter { it.isDirectory }.flatMap { module ->
            module.listFiles().orEmpty().filter {
                it.resolve("classes.list").isFile || it.resolve("payload-options.gradle.kts").isFile
            }.map { group ->
                "${module.name}/${group.name}" to "extensions/hxreborn/${module.name}-${group.name}.mpe"
            }
        }.toMap()
    }

    @Test
    fun `every exporting module has exactly one resource and every resource one module`() {
        val modulesByResource = moduleResources.entries.groupBy({ it.value }, { it.key })

        assertEquals(emptyMap(), modulesByResource.filterValues { it.size > 1 })
        assertEquals(modulesByResource.keys, ExtensionPayloads.resourceNames.toSet() - ExtensionPayloads.separatelyBuiltResources)
    }

    // The only extension payloads a patch in this repo loads: the three
    // Candy Crush Saga payloads. The shared extension groups are built but
    // not loaded by any Candy Crush Saga patch.
    private val loadedResources = setOf(
        "extensions/hxreborn/candycrushsaga-boosters.mpe",
        "extensions/hxreborn/candycrushsaga-game-modifiers.mpe",
        "extensions/hxreborn/candycrushsaga-server-responses.mpe",
    )

    @Test
    fun `every loaded resource has exactly one loader patch`() {
        val loadersByResource = BundlePatches.declared
            .flatMap { declared ->
                BundlePatches.payloadsLoadedDirectlyBy(declared.patch)
                    .map { it to declared.patch }
            }
            .groupBy({ it.first }, { it.second })
            .mapValues { (_, patches) -> patches.toSet().size }

        assertEquals(loadedResources.associateWith { 1 }, loadersByResource)
    }

    private val syntheticSuffix = Regex("""(?:-IA|[$]-CC|[$][$]ExternalSynthetic.*)$""")

    @Test
    fun `every payload dex holds exactly the classes its list names`() {
        val problems = mutableListOf<String>()
        for ((directory, resource) in moduleResources) {
            val classList = File("../extensions/$directory/classes.list")
            if (!classList.isFile) continue
            val removedList = File("../extensions/$directory/removed.list")
            val removed = if (removedList.isFile) removedList.readLines().filter { it.isNotBlank() }.toSet() else emptySet()
            val listed = classList.readLines().filter { it.isNotBlank() && it !in removed }.toSet()
            val packaged = ExtensionPayloads.classes(resource)
                .map { it.type.removePrefix("L").removeSuffix(";").replace(syntheticSuffix, "") }
                .filterNot { it.endsWith("/R") }
                .toSet()
            if (packaged != listed) {
                problems += "$resource: listed but not packaged ${listed - packaged}, packaged but not listed ${packaged - listed}"
            }
        }

        assertEquals(emptyList(), problems)
        assertTrue(moduleResources.size > 20, "the scan found too few modules to trust: ${moduleResources.size}")
    }

    private val extensionTypePrefixes = listOf("Lapp/hxreborn/extension/", "Lapp/morphe/extension/")

    private fun unresolvedExtensionReferences(): List<String> {
        val definedByPayload = ExtensionPayloads.resourceNames.associateWith { name ->
            ExtensionPayloads.classes(name).map { it.type }.toSet()
        }
        return BundlePatches.declared.filter { it.patch.name != null }.flatMap { declared ->
            val loaded = BundlePatches.payloadsLoadedBy(declared.patch)
            val defined = loaded.flatMap { definedByPayload.getValue(it) }.toSet()
            loaded.flatMap { payload ->
                ExtensionPayloads.referencedTypes(payload)
                    .filter { type -> extensionTypePrefixes.any(type::startsWith) && type !in defined }
                    .map { type -> "${declared.className}#${declared.field} loads $payload, which references $type" }
            }
        }.distinct()
    }

    @Test
    fun `every payload a patch loads finds the extension classes it references in that patch's payloads`() {
        val selectablePatchesLoadingPayloads = BundlePatches.declared
            .count { it.patch.name != null && BundlePatches.payloadsLoadedBy(it.patch).isNotEmpty() }

        assertEquals(emptyList(), unresolvedExtensionReferences())
        assertTrue(selectablePatchesLoadingPayloads >= 5, "only $selectablePatchesLoadingPayloads patches load a payload")
    }

    private fun unresolvedExtensionMembers(): List<String> {
        val classesByPayload = ExtensionPayloads.resourceNames.associateWith { ExtensionPayloads.classes(it) }
        return BundlePatches.declared.filter { it.patch.name != null }.flatMap { declared ->
            val loaded = BundlePatches.payloadsLoadedBy(declared.patch)
            val defined = loaded.flatMap { classesByPayload.getValue(it) }.associateBy { it.type }
            loaded.flatMap { payload ->
                ExtensionPayloads.unresolvedMembers(ExtensionPayloads.memberReferences(payload), defined)
                    .map { "${declared.className}#${declared.field} loads $payload, which references missing $it" }
            }
        }.distinct()
    }

    @Test
    fun `every member a loaded payload references exists in that patch's payloads`() {
        assertEquals(emptyList(), unresolvedExtensionMembers())
    }

    @Test
    fun `member check reports a called method its class no longer declares`() {
        // GlassSurface (in the glass-navigation payload) calls NightMode.isActive.
        val nightModeType = "Lapp/hxreborn/extension/shared/nightmode/NightMode;"
        val nightMode = ExtensionPayloads.classes("extensions/hxreborn/shared-night-mode.mpe").single { it.type == nightModeType }
        val references = ExtensionPayloads.memberReferences("extensions/hxreborn/shared-glass-navigation.mpe")
        val called = references.filterIsInstance<MethodReference>().first { it.definingClass == nightModeType }
        val withoutCalledMethod = ImmutableClassDef(
            nightMode.type, nightMode.accessFlags, nightMode.superclass, nightMode.interfaces, nightMode.sourceFile,
            nightMode.annotations, nightMode.fields, nightMode.methods.filterNot { MethodUtil.methodSignaturesMatch(it, called) },
        )

        assertEquals(emptyList(), ExtensionPayloads.unresolvedMembers(references, mapOf(nightModeType to nightMode)))
        assertEquals(
            listOf(called.toString()),
            ExtensionPayloads.unresolvedMembers(references, mapOf(nightModeType to withoutCalledMethod)),
        )
    }
}
