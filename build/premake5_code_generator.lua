rive = '../rive-runtime'

dofile(path.join(path.getabsolute(rive), 'premake5.lua'))

local scripting = _OPTIONS['with_rive_scripting']
if scripting then
    dofile(path.join(path.getabsolute(rive), 'decoders', 'premake5.lua'))
    filter({})
end

-- Embed the versions in the binary, including in builds without a Git checkout.
local version = assert(io.readfile('../VERSION'), 'Cannot read VERSION')
version = assert(version:match('^%s*([%w.+-]+)%s*$'), 'Invalid VERSION')
local runtimeCommit = 'b54941983daf40b74ab4645605c107b55e20054d'
if os.isfile(rive .. '/.git') or os.isdir(rive .. '/.git') then
    local head = os.outputof('git -C ../rive-runtime rev-parse HEAD')
    if head and #head == 40 and head:match('^%x+$') then
        runtimeCommit = head
    end
end
local header = path.join(RIVE_BUILD_OUT, 'generator_version.h')
local content = string.format([[
#pragma once
inline constexpr char generatorVersion[] = "%s";
inline constexpr char runtimeCommit[] = "%s";
]], version, runtimeCommit)
if io.readfile(header) ~= content then
    assert(io.writefile(header, content), 'Cannot write ' .. header)
end

project('rive_code_generator')
do
    kind('ConsoleApp')
    language('C++')
    cppdialect('C++17')

    includedirs({
        '../include',
        RIVE_BUILD_OUT,
        rive .. '/include',
        '../external/',
    })

    links({ 'rive' })
    filter 'system:linux'
        links({ 'pthread' })
    filter {}
    if scripting then
        links({ 'luau_vm', 'rive_decoders' })
        if not _OPTIONS['no_rive_png'] then
            links({ 'libpng', 'zlib' })
        end
        if not _OPTIONS['no_rive_jpeg'] then
            links({ 'libjpeg' })
        end
        if not _OPTIONS['no_rive_webp'] then
            links({ 'libwebp' })
        end
    end

    files({
        '../src/**.cpp',
        rive .. '/utils/no_op_factory.cpp',
    })

    -- buildoptions({ '-Wall', '-fno-exceptions', '-fno-rtti' })
    buildoptions({ '-Wall', '-fexceptions', '-fno-rtti' })

    -- filter({ 'system:macosx' })
    -- do
    --     links({
    --         'Cocoa.framework',
    --         -- 'CoreText.framework', 
    --     })
    -- end

    filter "action:vs*"
        buildoptions { "/EHsc" }
    filter {}
end
