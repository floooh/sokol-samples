import { type Builder, type Configurer } from 'jsr:@floooh/fibs@^1';
import { addImports } from './fibs-scripts/imports.ts';
import { addLibs } from './fibs-scripts/libs.ts';
import { addConfigs } from './fibs-scripts/configs.ts';
import { addWebPageCommand } from './fibs-scripts/webpage.ts';
import { addSokolAppSamples } from './fibs-scripts/sapp.ts';
import { addD3d11Samples } from './fibs-scripts/d3d11.ts';
import { addGlfwSamples } from './fibs-scripts/glfw.ts';
import { addMetalSamples } from './fibs-scripts/metal.ts';
import { addEmscriptenSamples } from './fibs-scripts/emscripten.ts';

// setting 'shdc' selects the shader compiler for the sapp samples:
// - 'sokol-shdc' (default): prebuilt sokol-shdc
// - 'skcc': experimental skcc, built from source (run './fibs skcc install' once)
const SHDC_VALUES = ['sokol-shdc', 'skcc'];

export function configure(c: Configurer) {
    addConfigs(c);
    addImports(c);
    addWebPageCommand(c);
    c.addSetting({
        name: 'shdc',
        default: 'sokol-shdc',
        validate: (_p, value) => ({
            valid: SHDC_VALUES.includes(value),
            hint: `must be one of: ${SHDC_VALUES.join(', ')}`,
        }),
    });
}

export function build(b: Builder) {
    if (b.isMsvc()) {
        b.addCompileOptions([
            '/wd4324', // structure was padded due to alignment specifier
        ]);
    }
    addLibs(b);
    const cfg = b.activeConfig();
    if (cfg.options.sappSamples) {
        const shaderJob = (b.setting('shdc').value === 'skcc') ? 'sokolskcc' : 'sokolshdc';
        addSokolAppSamples(b, shaderJob);
    } else if (cfg.options.d3d11Samples) {
        addD3d11Samples(b);
    } else if (cfg.options.glfwSamples) {
        addGlfwSamples(b);
    } else if (cfg.options.metalSamples) {
        addMetalSamples(b);
    } else if (cfg.name.startsWith('emsc-')) {
        addEmscriptenSamples(b);
    }
}
