package me.magnum.melonds.common.opengl

import me.magnum.melonds.common.opengl.shaders.SmoothFilterShaders
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/** Runs the #ifdef blocks of the deband shaders, as there is no GLSL compiler on the JVM, and checks what is left. */
class DebandShaderSourceTest {

    private val screenShaders = listOf("Sharp" to SmoothFilterShaders.SharpShader, "Linear" to SmoothFilterShaders.LinearShader)

    @Test
    fun screenShadersAssembleWithDeband() {
        for ((name, source) in screenShaders) {
            for (screenColors in ScreenColors.entries) {
                val code = compiledSource(source, screenColors, listOf("DEBAND"))
                val label = "$name, screen colors $screenColors"
                assertEquals(label, 1, Regex("""\bvec3 deband\(""").findAll(code).count())
                // The definition and the one call in main()
                assertEquals(label, 2, Regex("""\bdeband\(""").findAll(code).count())
                assertEquals(label, screenColors != ScreenColors.NONE, code.contains("pow("))
                assertNoDuplicateNames(label, code)
                assertDeclaredBeforeUse(label, code)
            }
        }
    }

    @Test
    fun screenShadersWithoutDebandHaveNoneOfIt() {
        for ((name, source) in screenShaders) {
            val code = compiledSource(source, ScreenColors.DS, emptyList())
            assertFalse(name, code.contains("deband", ignoreCase = true))
            assertNoDuplicateNames(name, code)
        }
    }

    @Test
    fun prePassStillAssembles() {
        val code = compiledSource(SmoothFilterShaders.DebandPrePassShader, ScreenColors.NONE, emptyList())
        assertEquals(1, Regex("""\bvec3 deband\(""").findAll(code).count())
        assertEquals(2, Regex("""\bdeband\(""").findAll(code).count())
        assertNoDuplicateNames("pre-pass", code)
        assertDeclaredBeforeUse("pre-pass", code)
    }

    @Test
    fun eachShaderUsesItsOwnTextureFunction() {
        // Sharp is GLSL ES 3.00 (texture()), Linear and the pre-pass are 1.00 (texture2D())
        val sharp = compiledSource(SmoothFilterShaders.SharpShader, ScreenColors.NONE, listOf("DEBAND"))
        assertFalse(sharp.contains("texture2D("))
        for (source in listOf(SmoothFilterShaders.LinearShader, SmoothFilterShaders.DebandPrePassShader)) {
            val code = compiledSource(source, ScreenColors.NONE, listOf("DEBAND"))
            assertFalse(Regex("""\btexture\(""").containsMatchIn(code))
        }
    }

    @Test
    fun definesGoAfterTheVersionLineInOrder() {
        val lines = ShaderFactory.fragmentShaderSource(SmoothFilterShaders.SharpShader, ScreenColors.DS, listOf("DEBAND")).lines()
        assertEquals(listOf("#version 300 es", "#define COLOR_CORRECTION", "#define DEBAND"), lines.take(3))
        val linear = ShaderFactory.fragmentShaderSource(SmoothFilterShaders.LinearShader, ScreenColors.DS, listOf("DEBAND")).lines()
        assertEquals(listOf("#define COLOR_CORRECTION", "#define DEBAND"), linear.take(2))
    }

    @Test
    fun colorCorrectionAloneIsAsBefore() {
        val source = SmoothFilterShaders.SharpShader.fragmentShaderSource
        val versionEnd = source.indexOf('\n') + 1
        val expected = source.substring(0, versionEnd) + "#define COLOR_CORRECTION\n" + source.substring(versionEnd)
        assertEquals(expected, ShaderFactory.fragmentShaderSource(SmoothFilterShaders.SharpShader, ScreenColors.DS))
        assertEquals(source, ShaderFactory.fragmentShaderSource(SmoothFilterShaders.SharpShader, ScreenColors.NONE))
    }

    @Test
    fun eachScreenColorsCompilesOnlyItsOwnProfile() {
        val bodies = mapOf(
            ScreenColors.NONE to "    return rgb;",
            ScreenColors.DS to """
                |    vec3 c = pow(clamp(rgb, 0.0, 1.0), vec3(1.91)) * 0.89;
                |    c = mat3(0.87, 0.1, 0.1, 0.255, 0.645, 0.17, -0.125, 0.255, 0.73) * c;
                |    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 1.91));
            """.trimMargin(),
            ScreenColors.GBA to """
                |    vec3 c = pow(clamp(rgb, 0.0, 1.0), vec3(3.0));
                |    c = mat3(0.865, 0.0575, 0.0575, 0.1225, 0.925, 0.1225, 0.0125, 0.0125, 0.82) * c;
                |    return pow(clamp(c, 0.0, 1.0), vec3(1.0 / 2.2));
            """.trimMargin(),
        )
        for ((name, source) in screenShaders) {
            for ((screenColors, body) in bodies) {
                val code = compiledSource(source, screenColors, emptyList()).lines().filter { it.isNotBlank() }.joinToString("\n")
                val finishColor = code.substringAfter("vec3 finishColor(vec3 rgb) {\n").substringBefore("\n}")
                assertEquals("$name, screen colors $screenColors", body, finishColor)
            }
        }
    }

    private fun compiledSource(source: ShaderProgramSource, screenColors: ScreenColors, extraDefines: List<String>): String {
        return preprocess(ShaderFactory.fragmentShaderSource(source, screenColors, extraDefines))
    }

    // The #define / #ifdef / #ifndef / #else / #endif subset the shaders use; GL_FRAGMENT_PRECISION_HIGH counts as defined
    private fun preprocess(code: String): String {
        val defined = mutableSetOf("GL_FRAGMENT_PRECISION_HIGH")
        // Whether each open block is taken
        val taken = ArrayDeque<Boolean>()
        val output = StringBuilder()
        for (line in code.lines()) {
            val trimmed = line.trim()
            val isActive = taken.all { it }
            when {
                trimmed.startsWith("#ifdef ") -> taken.addLast(trimmed.removePrefix("#ifdef ").trim() in defined)
                trimmed.startsWith("#ifndef ") -> taken.addLast(trimmed.removePrefix("#ifndef ").trim() !in defined)
                trimmed == "#else" -> taken.addLast(!taken.removeLast())
                trimmed == "#endif" -> taken.removeLast()
                trimmed.startsWith("#define ") -> if (isActive) defined.add(trimmed.removePrefix("#define ").trim())
                trimmed.startsWith("#") && !trimmed.startsWith("#version") -> fail("Unexpected directive: $trimmed")
                // Comments dropped, so a name in one doesn't count as a use
                isActive -> output.append(line.substringBefore("//")).append('\n')
            }
        }
        assertTrue("Unbalanced #ifdef", taken.isEmpty())
        return output.toString()
    }

    private val functionDefinition = Regex("""^\s*(?:void|bool|float|int|vec[234]|ivec[234])\s+(\w+)\s*\([^;]*\{\s*$""")
    // Top level only: globals start at the line's start
    private val globalDeclaration = Regex("""^(?:const\s+\w+|uniform\s+(?:highp\s+|mediump\s+)?\w+|varying\s+\w+|in\s+\w+|out\s+\w+)\s+(\w+)""")

    private fun declaredNames(code: String): List<Pair<String, Int>> {
        var offset = 0
        val names = ArrayList<Pair<String, Int>>()
        for (line in code.lines()) {
            (functionDefinition.find(line) ?: globalDeclaration.find(line))?.let { names.add(it.groupValues[1] to offset) }
            offset += line.length + 1
        }
        return names
    }

    private fun assertNoDuplicateNames(label: String, code: String) {
        val duplicates = declaredNames(code).groupBy { it.first }.filterValues { it.size > 1 }.keys
        assertTrue("$label declares $duplicates twice", duplicates.isEmpty())
    }

    private fun assertDeclaredBeforeUse(label: String, code: String) {
        val declarations = declaredNames(code).toMap()
        // topScreenEnd and bottomScreenStart are macros for frameLayout's parts, so it's frameLayout that has to come first
        for (name in listOf("tex", "texSize", "topScreenWidth", "frameLayout", "screenColumns", "screenBand", "sampleScreen",
                "hash12", "debandClose", "debandRing", "deband", "DEBAND_THRESHOLD", "DEBAND_RANGE", "DEBAND_GRAIN")) {
            val declaredAt = declarations[name]
            if (declaredAt == null) {
                fail("$label doesn't declare $name")
                return
            }
            val firstUse = Regex("""\b$name\b""").find(code)!!.range.first
            assertTrue("$label uses $name before declaring it", firstUse >= declaredAt)
        }
    }
}
