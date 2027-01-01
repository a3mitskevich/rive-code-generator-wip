rive = '../rive-runtime'

dofile(path.join(path.getabsolute(rive), 'premake5.lua'))

local scripting = _OPTIONS['with_rive_scripting']
if scripting then
    dofile(path.join(path.getabsolute(rive), 'decoders', 'premake5.lua'))
    filter({})
end

project('rive_code_generator')
do
    kind('ConsoleApp')
    language('C++')
    cppdialect('C++17')

    includedirs({
        '../include',
        rive .. '/include',
        '../external/',
    })

    links({ 'rive' })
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