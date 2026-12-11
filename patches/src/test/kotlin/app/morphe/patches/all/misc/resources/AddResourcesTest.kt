/*
 * Copyright (C) 2026 hxreborn
 * SPDX-License-Identifier: GPL-3.0-only
 */
package app.morphe.patches.all.misc.resources

import app.morphe.patches.elements
import app.morphe.patches.parseManifest
import java.io.File
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertTrue

private val ADDRESOURCES = File("src/main/resources/addresources")

private val APP_IDS = ADDRESOURCES.resolve("values").list().orEmpty().sorted()

private val FORMAT_SPECIFIER = Regex("%(\\d+\\$)?[sd]")

private val UNESCAPED_QUOTE = Regex("(?<!\\\\)['\"]")

internal class AddResourcesTest {
    private fun strings(locale: AppLocale, appId: String): Map<String, String>? {
        val file = ADDRESOURCES.resolve("${locale.getSrcLocaleFolderName()}/$appId/strings.xml")
        if (!file.isFile) return null
        return parseManifest(file.readText()).elements("string")
            .associate { it.getAttribute("name") to it.textContent }
    }

    private fun defaultStrings(appId: String) = checkNotNull(strings(localesEnglish.single(), appId)) { appId }

    private fun unescaped(text: String) = text.replace("\\'", "'").replace("\\\"", "\"").replace("\\\\", "\\")

    @Test
    fun `translate only strings the default locale has, with the same format arguments`() {
        APP_IDS.forEach { appId ->
            val defaults = defaultStrings(appId)
            localesViber.filterNot { it.isDefaultLocale() }.forEach { locale ->
                strings(locale, appId)?.forEach { (name, text) ->
                    val english = checkNotNull(defaults[name]) { "$locale $appId has extra $name" }
                    assertEquals(
                        FORMAT_SPECIFIER.findAll(english).map { it.value }.sorted().toList(),
                        FORMAT_SPECIFIER.findAll(text).map { it.value }.sorted().toList(),
                        "$locale $appId $name",
                    )
                }
            }
        }
    }

    @Test
    fun `escape every quote in bundled strings`() {
        APP_IDS.forEach { appId ->
            localesViber.forEach { locale ->
                strings(locale, appId)?.forEach { (name, text) ->
                    assertTrue(!UNESCAPED_QUOTE.containsMatchIn(text), "$locale $appId $name")
                }
            }
        }
    }

    @Test
    fun `bundle every translation as converted JSON`() {
        APP_IDS.forEach { appId ->
            localesViber.filterNot { it.isDefaultLocale() }.forEach { locale ->
                val translated = strings(locale, appId) ?: return@forEach
                val json = javaClass.getResourceAsStream(
                    "/addresources-json/${locale.getSrcLocaleFolderName()}/$appId.json",
                )
                assertNotNull(json, "$locale $appId")
                val text = json.use { it.readBytes().decodeToString() }
                translated.keys.forEach { name -> assertTrue("\"$name\":" in text, "$locale $appId $name") }
            }
        }
    }
}
