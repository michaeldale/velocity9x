# Velocity9x family-manifest loader.
#
# Dot-source this from a build script. It reads packaging\families\*\family.psd1
# with Import-PowerShellDataFile (built into PowerShell 5.1, evaluates no code),
# validates the schema, and derives the cross-family audit rules that keep one
# family's chip code out of another family's binary.
#
# See docs\plans\multi-chip-restructure.md and, once written,
# docs\specifications\family-manifest.md.

$script:V9xFamilySchemaVersion = 1

# The engine vocabulary, spelled without the V9X_DD_ENGINE_TYPE_ /
# V9X_DD_ENGINE_CAP_ prefix that include\velocity9x\engine_abi.h gives it. The
# generated host family matrix pastes the prefix back on, so a name that is not
# in this list would become a compile error rather than a silent zero - but
# catching it here names the manifest and the chip instead.
$script:V9xEngineTypes = @('NONE', 'S3_VIRGE_DX', 'S3_TRIO64',
                           'INTEL_GEN3', 'ATI_MACH64', 'ATI_RAGE2',
                           'SIS_6326', 'MGA', 'TDFX', 'INTEL_GEN75',
                           'ATI_RAGE128', 'ATI_EVERGREEN', 'ATI_VI', 'NV3',
                           'ATI_RS690', 'ATI_R600', 'NV50', 'ATI_RV280',
                           'ATI_RV515', 'NV34', 'ATI_SOC15', 'ATI_RV380',
                           'VM_DISPI', 'VM_SVGA3D', 'GF100',
                           'GA102')
$script:V9xEngineCaps = @('SOLID_FILL', 'SCREEN_COPY', 'FLIP', 'VBLANK', 'D3D')

function Get-V9xFamilyRoot {
    param([Parameter(Mandatory = $true)][string]$RepoRoot)
    Join-Path $RepoRoot "packaging\families"
}

function Get-V9xFamilyIds {
    param([Parameter(Mandatory = $true)][string]$RepoRoot)

    $root = Get-V9xFamilyRoot -RepoRoot $RepoRoot
    if (-not (Test-Path -LiteralPath $root)) {
        throw "No family manifests directory at $root."
    }
    @(Get-ChildItem -LiteralPath $root -Directory |
        Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "family.psd1") } |
        ForEach-Object { $_.Name } | Sort-Object)
}

function Assert-V9xFamilyKeys {
    param(
        [Parameter(Mandatory = $true)]$Table,
        [Parameter(Mandatory = $true)][string[]]$Required,
        [Parameter(Mandatory = $true)][string]$Context
    )

    if ($Table -isnot [hashtable]) {
        throw "$Context must be a hashtable."
    }
    $missing = @($Required | Where-Object { -not $Table.ContainsKey($_) })
    if ($missing.Count -ne 0) {
        throw "$Context is missing key(s): $($missing -join ', ')."
    }
}

function Test-V9xFamilyShipsGlide {
    <#
      Does this family's package carry the Velocity9x GLIDE2X.DLL and
      GLIDE3X.DLL? True unless the manifest sets Package.GlideWrappers to
      $false. One definition so the package builder, the INF generator and
      its assertion cannot disagree.
    #>
    param([Parameter(Mandatory = $true)]$Family)

    return -not ($Family.Package -is [hashtable] -and
                 $Family.Package.ContainsKey('GlideWrappers') -and
                 $Family.Package.GlideWrappers -eq $false)
}

function Test-V9xFamilyHasApertureHook {
    <#
      Does this family fill the ops table's read_aperture slot?

      That single fact decides both halves of the mini-VDD collection rule, so
      it is detected in one place and consumed twice - here for "no hook means
      the collection is mandatory", and in check-tree.ps1 for "a hook means the
      collection is forbidden". Two independent detections could disagree.

      Read from the family's own sources rather than declared in the manifest,
      so the manifest cannot drift away from the code. The pattern matches the
      ops table's initialiser line - a bare identifier ending in read_aperture -
      and deliberately not prose, so a comment mentioning the hook in the past
      tense does not count as having one (which is exactly what ati_hw16.c has).
    #>
    param(
        [Parameter(Mandatory = $true)]$Family,
        [Parameter(Mandatory = $true)][string]$RepoRoot
    )

    foreach ($source in @($Family.Build.Sources)) {
        $sourcePath = Join-Path $RepoRoot $source.Path
        if (-not (Test-Path -LiteralPath $sourcePath)) { continue }
        $sourceText = Get-Content -LiteralPath $sourcePath -Raw
        if ($sourceText -match '(?m)^\s*[A-Za-z_][A-Za-z0-9_]*read_aperture\s*,\s*$') {
            return $true
        }
    }
    return $false
}

function Test-V9xFamilyManifest {
    param(
        [Parameter(Mandatory = $true)]$Family,
        [Parameter(Mandatory = $true)][string]$Id,
        # Needed to resolve Build.Sources paths for the aperture-hook check
        # below. Optional so an existing caller that only has the manifest can
        # still run every other assertion.
        [string]$RepoRoot
    )

    Assert-V9xFamilyKeys -Table $Family -Context "Family $Id" -Required @(
        'SchemaVersion', 'Id', 'DisplayName', 'Description',
        'Chips', 'Backend', 'Build', 'Audit', 'Inf', 'Floppy', 'Vm')
    if ($Family.SchemaVersion -ne $script:V9xFamilySchemaVersion) {
        throw ("Family $Id declares schema version {0}; this loader understands {1}." -f
               $Family.SchemaVersion, $script:V9xFamilySchemaVersion)
    }
    if ($Family.Id -ne $Id) {
        throw "Family in packaging\families\$Id declares Id '$($Family.Id)'."
    }
    if ($Family.Id -notmatch '^[a-z0-9]+(-[a-z0-9]+)*$') {
        throw "Family id '$($Family.Id)' must be lowercase kebab-case."
    }

    $chips = @($Family.Chips)
    if ($chips.Count -eq 0) {
        throw "Family $Id declares no chips."
    }
    foreach ($chip in $chips) {
        Assert-V9xFamilyKeys -Table $chip -Context "Family $Id chip" -Required @(
            'Id', 'Name', 'VendorId', 'DeviceId', 'DeviceDesc', 'Modes', 'Audit',
            'EngineType', 'EngineCaps', 'VideoMemoryBytes')
        if ($chip.EngineType -notin $script:V9xEngineTypes) {
            throw ("Family $Id chip $($chip.Id) declares unknown EngineType " +
                   "'$($chip.EngineType)'. Known: " +
                   ($script:V9xEngineTypes -join ', '))
        }
        foreach ($cap in @($chip.EngineCaps)) {
            if ($cap -notin $script:V9xEngineCaps) {
                throw ("Family $Id chip $($chip.Id) declares unknown EngineCap " +
                       "'$cap'. Known: " + ($script:V9xEngineCaps -join ', '))
            }
        }
        # A chip with no engine cannot have engine capabilities. This is the
        # rule the 32-bit HAL relies on: it resolves no ops table for
        # V9X_DD_ENGINE_TYPE_NONE, so anything the manifest claimed there would
        # be advertised and then never served.
        if ($chip.EngineType -eq 'NONE' -and @($chip.EngineCaps).Count -ne 0) {
            throw ("Family $Id chip $($chip.Id) has EngineType NONE but claims " +
                   "capabilities: $(@($chip.EngineCaps) -join ', ').")
        }
        if ([uint32]$chip.VideoMemoryBytes -eq 0) {
            throw "Family $Id chip $($chip.Id) declares no VideoMemoryBytes."
        }
        foreach ($field in @('VendorId', 'DeviceId')) {
            if ($chip.$field -notmatch '^[0-9A-F]{4}$') {
                throw ("Family $Id chip $($chip.Id) has a non-canonical $field " +
                       "'$($chip.$field)'; use four uppercase hex digits.")
            }
        }

        # ClassOnly: a chip that claims no PCI id. It carries the family's
        # mode table, symbols and strings for the cards the family reaches
        # only through its Inf.ManualSelect compatible id (the vbe tier's
        # PCI\CC_0300), and gets no model line, registry row or release
        # hardware id. Its ids are 0000:0000, which no PCI function has,
        # so nothing can mistake it for a claim. Added 2026-12-15 when
        # 1234:1111, vbe's only named card, moved to the vm family
        # (docs\plans\vm-family.md).
        if ($chip.ContainsKey('ClassOnly')) {
            if ($chip.ClassOnly -isnot [bool]) {
                throw "Family $Id chip $($chip.Id) ClassOnly must be a boolean."
            }
        }
        if (Test-V9xChipClassOnly -Chip $chip) {
            if ($chip.VendorId -ne '0000' -or $chip.DeviceId -ne '0000') {
                throw ("Family $Id chip $($chip.Id) is ClassOnly, so its " +
                       "VendorId and DeviceId must be 0000.")
            }
            foreach ($claim in @('SubsystemId', 'Aliases', 'RevisionModels')) {
                if ($chip.ContainsKey($claim)) {
                    throw ("Family $Id chip $($chip.Id) is ClassOnly and so " +
                           "may not declare $claim.")
                }
            }
            if (-not ($Family.Inf -is [hashtable] -and
                      $Family.Inf.ContainsKey('ManualSelect') -and
                      $Family.Inf.ManualSelect.ContainsKey('CompatibleId'))) {
                throw ("Family $Id chip $($chip.Id) is ClassOnly, but the " +
                       "family has no Inf.ManualSelect CompatibleId, so " +
                       "nothing could bind it.")
            }
        } elseif ($chip.VendorId -eq '0000') {
            throw ("Family $Id chip $($chip.Id) names vendor 0000; only a " +
                   "ClassOnly chip may.")
        }

        # Aliases: further PCI device ids the chip's own code drives unchanged.
        #
        # An alias is a binding, not a claim. It shares the chip's registers,
        # engine, mode list and INF install section, and it is deliberately NOT
        # a chip: chips must each carry a VM target and be covered by the mode
        # matrix, and an alias has run under neither. Promoting one to a chip
        # is what a guest profile licenses. An alias that a physical card has
        # nonetheless been measured on says so in MeasuredOn, which the INF
        # header prints in place of "not validated"; the field records where,
        # not what, so it is a pointer to the decision docs rather than a
        # claim in its own right. See the Aliases section of
        # docs\specifications\family-manifest.md.
        foreach ($alias in @($chip.Aliases | Where-Object { $_ })) {
            Assert-V9xFamilyKeys -Table $alias -Required @(
                'DeviceId', 'Name', 'DeviceDesc') `
                -Context "Family $Id chip $($chip.Id) alias"
            if ($alias.ContainsKey('MeasuredOn')) {
                if (-not ($alias.MeasuredOn -is [string]) -or
                    $alias.MeasuredOn.Trim().Length -eq 0) {
                    throw ("Family $Id chip $($chip.Id) alias " +
                           "$($alias.DeviceId) MeasuredOn must be a non-empty " +
                           "string naming the machine it was measured on.")
                }
                # It is emitted into an INF comment line, where a line break
                # would end the comment and start a directive.
                if ($alias.MeasuredOn -match '[\r\n]') {
                    throw ("Family $Id chip $($chip.Id) alias " +
                           "$($alias.DeviceId) MeasuredOn may not span lines.")
                }
            }
            if ($alias.DeviceId -notmatch '^[0-9A-F]{4}$') {
                throw ("Family $Id chip $($chip.Id) has a non-canonical alias " +
                       "DeviceId '$($alias.DeviceId)'; use four uppercase hex " +
                       "digits.")
            }
            # An alias id is emitted into the INF and compiled into the 16-bit
            # device table beside its chip's, so a collision there would be two
            # models and two scan entries for one card.
            if ($alias.DeviceId -eq $chip.DeviceId) {
                throw ("Family $Id chip $($chip.Id) declares an alias for its " +
                       "own DeviceId $($chip.DeviceId).")
            }
            # Emitted inline and double-quoted into a SetupX model line, the
            # same three characters that would corrupt a manual-select one.
            foreach ($bad in @(',', '=', '%')) {
                if ($alias.DeviceDesc.Contains($bad)) {
                    throw ("Family $Id chip $($chip.Id) alias " +
                           "$($alias.DeviceId) DeviceDesc may not contain " +
                           "'$bad'; it is emitted inline into a SetupX model " +
                           "line.")
                }
            }
        }

        # Revision models: the same PCI device id, distinguished by the PCI
        # revision, so Windows Have Disk can name the part. They share this
        # chip's install section. They are not aliases: an alias is a
        # different device id and becomes a scan entry and a backend row.
        foreach ($model in @($chip.RevisionModels | Where-Object { $_ })) {
            Assert-V9xFamilyKeys -Table $model -Required @(
                'Name', 'DeviceDesc', 'Revisions') `
                -Context "Family $Id chip $($chip.Id) revision model"
            foreach ($bad in @(',', '=', '%')) {
                if ($model.DeviceDesc.Contains($bad)) {
                    throw ("Family $Id chip $($chip.Id) revision model " +
                           "$($model.Name) DeviceDesc may not contain " +
                           "'$bad'; it is emitted inline into a SetupX model " +
                           "line.")
                }
            }
            $seenRevision = @{}
            $revisions = @($model.Revisions)
            if ($revisions.Count -eq 0) {
                throw ("Family $Id chip $($chip.Id) revision model " +
                       "$($model.Name) lists no revisions.")
            }
            foreach ($rev in $revisions) {
                if ($rev -notmatch '^[0-9A-F]{2}$') {
                    throw ("Family $Id chip $($chip.Id) revision model " +
                           "$($model.Name) has a non-canonical revision " +
                           "'$rev'; use two uppercase hex digits.")
                }
                if ($seenRevision.ContainsKey($rev)) {
                    throw ("Family $Id chip $($chip.Id) revision model " +
                           "$($model.Name) lists revision $rev twice.")
                }
                $seenRevision[$rev] = $true
            }
        }
        if (@($chip.Modes).Count -eq 0) {
            throw "Family $Id chip $($chip.Id) declares no modes."
        }
        foreach ($mode in @($chip.Modes)) {
            Assert-V9xFamilyKeys -Table $mode -Required @(
                'BitsPerPixel', 'Width', 'Height', 'RefreshRate') `
                -Context "Family $Id chip $($chip.Id) mode"
        }
        Assert-V9xFamilyKeys -Table $chip.Audit -Required @('Required', 'Forbidden') `
            -Context "Family $Id chip $($chip.Id) Audit"
        foreach ($pattern in @($chip.Audit.NotDistinctive |
                               Where-Object { $_ })) {
            if ($pattern -notin @($chip.Audit.Required)) {
                throw ("Family $Id chip $($chip.Id) marks '$pattern' as not " +
                       'distinctive, but does not require it. The list names ' +
                       'which REQUIRED patterns are too generic to convict ' +
                       'another family; a pattern that is not required is not ' +
                       'one of them.')
            }
        }
        foreach ($pattern in (@($chip.Audit.Required) + @($chip.Audit.Forbidden))) {
            try {
                $null = [regex]::new($pattern)
            } catch {
                throw "Family $Id chip $($chip.Id) has invalid audit pattern '$pattern': $($_.Exception.Message)"
            }
        }
    }

    # The policy backend the registry dispatches to. Getter becomes a C call
    # in the generated backend_registry_table.inc, Header its #include, and
    # Sources the host builds' compile list - so a typo in any of them is a
    # build break, and the checks here exist only to name the manifest and the
    # key instead of a C error in a generated file.
    Assert-V9xFamilyKeys -Table $Family.Backend -Context "Family $Id Backend" -Required @(
        'Getter', 'Header', 'Sources')
    if ($Family.Backend.Getter -notmatch '^[A-Za-z_][A-Za-z0-9_]*$') {
        throw ("Family $Id Backend.Getter '$($Family.Backend.Getter)' is not a " +
               "C identifier.")
    }
    if ($Family.Backend.Header -notmatch '^[A-Za-z0-9_./-]+\.h$') {
        throw ("Family $Id Backend.Header '$($Family.Backend.Header)' is not a " +
               "forward-slash include path ending in .h.")
    }
    $backendSources = @($Family.Backend.Sources)
    if ($backendSources.Count -eq 0) {
        throw "Family $Id declares no Backend.Sources."
    }
    if ($RepoRoot) {
        if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot ("include\" + ($Family.Backend.Header -replace '/', '\'))))) {
            throw ("Family $Id Backend.Header '$($Family.Backend.Header)' does " +
                   "not exist under include\.")
        }
        foreach ($backendSource in $backendSources) {
            if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $backendSource))) {
                throw "Family $Id Backend.Sources names missing file $backendSource."
            }
        }
    }

    Assert-V9xFamilyKeys -Table $Family.Build -Context "Family $Id Build" -Required @(
        'Sources', 'Defines', 'RuntimeDefines', 'SkeletonOutput', 'PackageOutput')
    # Optional: absent means the mini-VDD keeps its boot-time VBE collection,
    # which is what tier-0 families (no read_aperture hook) require.
    if ($Family.Build.ContainsKey('MiniVddVbeCollect') -and
        $Family.Build.MiniVddVbeCollect -isnot [bool]) {
        throw "Family $Id Build.MiniVddVbeCollect must be a boolean when present."
    }
    $sources = @($Family.Build.Sources)
    if ($sources.Count -eq 0) {
        throw "Family $Id declares no build sources."
    }
    #
    # Half one of the collection rule: no read_aperture hook means the 4F9Ch
    # cache is the only way this family can learn where its framebuffer is, so
    # assembling the collection out leaves it with no aperture at all - Enable
    # refuses at stage 3 with fail-hardware-aperture and Windows falls back to
    # 4-bpp vga.drv. That shipped in the ati package and went unnoticed across
    # a release, because a package that builds is not a package that enables
    # (docs\issues\2026-08-26-ati-package-cannot-enable.md). The comment above
    # has always said this; now it is enforced.
    #
    # Half two - a family that HAS the hook must state whether it runs the
    # collection - is asserted in check-tree.ps1, which can see every family
    # at once.
    if ($RepoRoot -and $Family.Build.ContainsKey('MiniVddVbeCollect') -and
        $Family.Build.MiniVddVbeCollect -eq $false -and
        -not (Test-V9xFamilyHasApertureHook -Family $Family -RepoRoot $RepoRoot)) {
        throw ("Family $Id sets Build.MiniVddVbeCollect = `$false but does not " +
               "fill the read_aperture slot, so it has no way to learn its " +
               "framebuffer aperture and cannot enable. Either keep the " +
               "collection or give the family a read_aperture hook.")
    }
    $sourceNames = @($sources | ForEach-Object { $_.Name })
    $duplicateNames = @($sourceNames | Group-Object |
        Where-Object { $_.Count -gt 1 } | ForEach-Object { $_.Name })
    if ($duplicateNames.Count -ne 0) {
        throw "Family $Id repeats object name(s): $($duplicateNames -join ', ')."
    }

    # Build.Sources[].CodeSegment is the optional per-source text-segment name,
    # turned into wcc's -nt= by build-win16-ddi-skeleton.ps1. It exists because
    # the Win16 64 KiB limit is per segment, not per image, and the intel-gma
    # family reached it (docs\plans\intel-gma950-phase5.md). Optional on the
    # MiniVddVbeCollect precedent: a family that names none links byte for byte
    # as before, which is what keeps the s3 and mga2 goldens valid.
    #
    # Moving a source is NOT a local change. Every call that crosses the new
    # boundary becomes a far call, and wcc -mc compiles calls near by default,
    # so a missed declaration is a wild jump at run time rather than a link
    # error. The near-call gate in audit-family-binary.ps1 is what catches it.
    foreach ($source in $sources) {
        if (-not $source.ContainsKey('CodeSegment')) {
            continue
        }
        $codeSegment = $source.CodeSegment
        if ($codeSegment -isnot [string] -or $codeSegment -notmatch '^[A-Z][A-Z0-9_]{1,7}$') {
            throw ("Family $Id source $($source.Name) sets CodeSegment " +
                   "'$codeSegment'; it must be 2-8 characters of uppercase " +
                   "letters, digits and underscore, starting with a letter.")
        }
        # The name MUST end in CODE. wlink decides whether an NE segment is
        # executable from the class-name suffix, and the name is used for both
        # the segment (-nt=) and the class (-nc=). A name that does not end in
        # CODE is emitted as a DATA segment - FIXED, SHARE, PRELOAD, READWRITE
        # and NOT EXECREAD - with no diagnostic from compiler or linker, and
        # the first call into it faults on the guest. Measured 2026-09-14:
        # 'S3PROOF' and 'S3PRFCOD' both came out DATA, 'S3CODE' and 'I9XXCODE'
        # came out CODE (docs\decisions\2026-09-14-intel-16-bit-code-segment-split.md).
        if ($codeSegment -notmatch 'CODE$') {
            throw ("Family $Id source $($source.Name) sets CodeSegment " +
                   "'$codeSegment', which does not end in CODE. Open Watcom's " +
                   "linker marks an NE segment executable by its class-name " +
                   "suffix, so this would silently link as a non-executable " +
                   "DATA segment and fault on the first call into it.")
        }
        # _TEXT is the compiler's own default and CONST/CONST2/_DATA/_BSS are
        # the runtime's. Naming one here would either be a no-op that reads
        # like a move, or would collide a code segment with a data one.
        if ($codeSegment -in @('_TEXT', 'CONST', 'CONST2', '_DATA', '_BSS', 'DGROUP')) {
            throw ("Family $Id source $($source.Name) sets CodeSegment " +
                   "'$codeSegment', which the compiler already owns.")
        }
    }

    # Chips[].Objects is what makes the per-object audit layer possible: a
    # multi-chip image checked only as a whole cannot tell one sibling's code
    # from another's. Optional, because a single-chip family gains nothing from
    # it - but a name that does not resolve to a real object would make the
    # audit silently skip the chip, so it is validated when present.
    foreach ($chip in @($Family.Chips)) {
        if (-not $chip.ContainsKey('Objects')) {
            continue
        }
        $unknown = @(@($chip.Objects | Where-Object { $_ }) |
            Where-Object { $_ -notin $sourceNames })
        if ($unknown.Count -ne 0) {
            throw ("Family $Id chip $($chip.Id) names object(s) the build does " +
                   "not produce: $($unknown -join ', ').")
        }
    }
    # A family whose chips all declare objects gets the per-object layer; one
    # that mixes declared and undeclared would audit some chips and not others,
    # which reads as coverage it does not have.
    $withObjects = @(@($Family.Chips) | Where-Object { $_.ContainsKey('Objects') }).Count
    if ($withObjects -ne 0 -and $withObjects -ne @($Family.Chips).Count) {
        throw ("Family $Id declares Objects for $withObjects of " +
               "$(@($Family.Chips).Count) chips; declare it for all or none.")
    }

    Assert-V9xFamilyKeys -Table $Family.Audit -Context "Family $Id Audit" -Required @(
        'RequiredInstructions', 'ForbiddenInstructions', 'RequiredMapSymbols')

    # Inf.ManualSelect is optional: a second models line with no hardware ID at
    # all, pickable only by hand from Have Disk. It exists for a card on a bus
    # Windows does not enumerate - the 486's VLB Trio64, root-enumerated as
    # *PNP0913 with no PCI bus to scan - where a PCI\VEN_ model can never bind.
    # The guard is deliberately outside a Generate = $false family's path:
    # no family uses it today.
    if ($Family.Inf -is [hashtable] -and $Family.Inf.ContainsKey('ManualSelect')) {
        $manual = $Family.Inf.ManualSelect
        Assert-V9xFamilyKeys -Table $manual -Required @('Description', 'VideoMemoryBytes') `
            -Context "Family $Id Inf.ManualSelect"
        if ($Family.Inf.Generate -eq $false) {
            throw ("Family $Id declares Inf.ManualSelect but Inf.Generate is " +
                   "false; a family that installs by guarded file replacement " +
                   "emits no models section for the model to sit in.")
        }
        if (-not $manual.Description) {
            throw "Family $Id Inf.ManualSelect declares an empty Description."
        }
        # The description is emitted inline and double-quoted into a SetupX
        # model line, so these three characters would corrupt the line itself: a
        # comma opens the hardware-ID field this model must not have, an equals
        # sign splits the model name from its install section, and a per cent
        # sign would be read as a %token% Assert-V9xInf then reports unresolved.
        foreach ($bad in @(',', '=', '%')) {
            if ($manual.Description.Contains($bad)) {
                throw ("Family $Id Inf.ManualSelect Description may not contain " +
                       "'$bad'; it is emitted inline into a SetupX model line.")
            }
        }
        # Assert-V9xInf's forbidden-substring list, applied here so the failure
        # names the manifest key rather than the generated text.
        foreach ($bad in @('DDC', 'carddvdd')) {
            if ($manual.Description.IndexOf($bad, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                throw ("Family $Id Inf.ManualSelect Description contains '$bad', " +
                       "which Assert-V9xInf forbids anywhere in a generated INF.")
            }
        }
        if ($manual.VideoMemoryBytes -isnot [int] -and
            $manual.VideoMemoryBytes -isnot [long]) {
            throw ("Family $Id Inf.ManualSelect VideoMemoryBytes must be an " +
                   "integer; got '$($manual.VideoMemoryBytes)'.")
        }
        if ([int64]$manual.VideoMemoryBytes -le 0) {
            throw ("Family $Id Inf.ManualSelect declares " +
                   "VideoMemoryBytes = $($manual.VideoMemoryBytes).")
        }
        # Optional. Emitted in the compatible-id field so a device the
        # enumerator detects for itself can be re-bound to this model after a
        # reboot; without one, Windows re-enumerates and reports the device as
        # not present. Deliberately not the hardware-id field, which would rank
        # it level with an exact match.
        if ($manual.ContainsKey('CompatibleId')) {
            if (-not $manual.CompatibleId) {
                throw "Family $Id Inf.ManualSelect declares an empty CompatibleId."
            }
            # One id, no field separators, and no %token% - the same three
            # characters the description may not carry, for the same reason.
            if ($manual.CompatibleId -notmatch '^\*?[A-Za-z0-9_.\\&-]+$') {
                throw ("Family $Id Inf.ManualSelect CompatibleId " +
                       "'$($manual.CompatibleId)' is not a single device id.")
            }
        }
        # Optional, default true. False moves DEFAULT,minivdd into the per-chip
        # registry sections so the manual model - which AddRegs only the shared
        # one - gets no mini-VDD. A Win9x display devnode is started by the VDD
        # loading the mini-VDD named there, so one that does not load leaves the
        # devnode short of DN_STARTED and Windows calls the device absent.
        if ($manual.ContainsKey('MiniVdd') -and $manual.MiniVdd -isnot [bool]) {
            throw ("Family $Id Inf.ManualSelect MiniVdd must be a boolean when " +
                   "present; got '$($manual.MiniVdd)'.")
        }
        $manualModes = @(Get-V9xFamilyManualSelectModes -Family $Family)
        if ($manualModes.Count -eq 0) {
            throw ("Family $Id Inf.ManualSelect leaves no modes: no mode every " +
                   "chip serves fits $($manual.VideoMemoryBytes) bytes.")
        }
        # The manual model AddRegs the shared Velocity9x.Registry, which is
        # where DEFAULT,Mode is written - so a default the manual MODES section
        # does not advertise would boot this model into an unlisted mode.
        $defaults = @($manualModes | Where-Object {
            ('{0},{1},{2}' -f $_.BitsPerPixel, $_.Width, $_.Height) -eq $Family.Inf.DefaultMode
        })
        if ($defaults.Count -eq 0) {
            throw ("Family $Id Inf.DefaultMode '$($Family.Inf.DefaultMode)' is " +
                   "not one of the $($manualModes.Count) modes its " +
                   "manual-select model advertises.")
        }
    }

    # Optional, default true: the package ships GLIDE2X.DLL and GLIDE3X.DLL.
    # A family whose card has its own Glide sets it false; check-tree
    # requires that of every family claiming a 3dfx chip.
    if ($Family.Package -is [hashtable] -and
        $Family.Package.ContainsKey('GlideWrappers') -and
        $Family.Package.GlideWrappers -isnot [bool]) {
        throw ("Family $Id Package.GlideWrappers must be a boolean when " +
               "present; got '$($Family.Package.GlideWrappers)'.")
    }

    Assert-V9xFamilyKeys -Table $Family.Floppy -Context "Family $Id Floppy" -Required @(
        'Include', 'Folder')
    if ($Family.Floppy.Include -and -not $Family.Floppy.Folder) {
        throw "Family $Id is on the floppy but names no folder."
    }
    if ($Family.Floppy.ContainsKey('ThirdDisk') -and
        (@($Family.Floppy.ThirdDisk).Count -eq 0 -or
         @($Family.Floppy.ThirdDisk | Where-Object {
             $_ -isnot [string] -or $_ -notmatch '^[A-Z0-9_]{1,8}\.[A-Z0-9]{1,3}$' }).Count -ne 0)) {
        throw ("Family $Id Floppy.ThirdDisk must list package files by their " +
               "8.3 upper-case names.")
    }
    Assert-V9xFamilyKeys -Table $Family.Vm -Context "Family $Id Vm" -Required @(
        'Emulator', 'Profile', 'Port', 'Modes')
    if ($Family.Vm.Emulator -ne 'none') {
        if (-not $Family.Vm.Profile -or [int]$Family.Vm.Port -le 0) {
            throw "Family $Id declares emulator '$($Family.Vm.Emulator)' but no profile/port."
        }
    }
    # One VM target per chip. A multi-chip family that declared only the
    # primary would let a mode-matrix pass on one chip read as a pass for the
    # family, which is exactly the claim the merge has to prove.
    if ($Family.Vm.ContainsKey('Targets')) {
        $chipIds = @(@($Family.Chips) | ForEach-Object { $_.Id })
        foreach ($vmTarget in @($Family.Vm.Targets)) {
            # A per-target Emulator overrides the family's, and 'none' means
            # this chip is real hardware only. That is not hypothetical: the
            # ati family pairs a Mach64 VT2 that 86Box emulates with a Rage
            # Mobility that nothing does, and demanding a profile and port for
            # the Mobility would mean inventing a guest that cannot exist.
            # Absent the key a target inherits the family emulator, so every
            # existing manifest behaves exactly as before.
            $targetEmulator = $Family.Vm.Emulator
            if ($vmTarget.ContainsKey('Emulator')) {
                $targetEmulator = $vmTarget.Emulator
            }
            if ($targetEmulator -eq 'none') {
                Assert-V9xFamilyKeys -Table $vmTarget -Required @('ChipId') `
                    -Context "Family $Id Vm target"
            } else {
                Assert-V9xFamilyKeys -Table $vmTarget -Required @('ChipId', 'Profile', 'Port') `
                    -Context "Family $Id Vm target"
            }
            if ($vmTarget.ChipId -notin $chipIds) {
                throw ("Family $Id declares a VM target for unknown chip " +
                       "'$($vmTarget.ChipId)'.")
            }
        }
        $covered = @(@($Family.Vm.Targets) | ForEach-Object { $_.ChipId } | Sort-Object -Unique)
        $uncovered = @($chipIds | Where-Object { $_ -notin $covered })
        if ($uncovered.Count -ne 0) {
            throw ("Family $Id declares VM targets but none for chip(s): " +
                   "$($uncovered -join ', ').")
        }
    } elseif (@($Family.Chips).Count -gt 1 -and $Family.Vm.Emulator -ne 'none') {
        throw ("Family $Id has $(@($Family.Chips).Count) chips and an emulator " +
               "but declares no Vm.Targets, so its mode matrix could only ever " +
               "cover one of them.")
    }
}

# The VM target for one chip, or the family's primary when it declares none.
function Get-V9xFamilyVmTarget {
    param(
        [Parameter(Mandatory = $true)]$Family,
        [string]$ChipId
    )

    # Filter the nulls rather than trusting Count: @($null) has one element in
    # PowerShell, so a family declaring no Vm.Targets - which a single-chip
    # family is not required to - would fall through to the per-target branch
    # and dereference $null. vbe was the first family with none.
    $targets = @($Family.Vm.Targets | Where-Object { $_ })
    if ($targets.Count -eq 0) {
        return [pscustomobject]@{
            ChipId = @(@($Family.Chips) | ForEach-Object { $_.Id })[0]
            Profile = $Family.Vm.Profile
            Port = [int]$Family.Vm.Port
        }
    }
    if (-not $ChipId) {
        $match = @($targets | Where-Object { $_.Profile -eq $Family.Vm.Profile })
        if ($match.Count -eq 0) { $match = @($targets) }
        $chosen = $match[0]
    } else {
        $chosen = @($targets | Where-Object { $_.ChipId -eq $ChipId })
        if ($chosen.Count -ne 1) {
            $known = (@($targets | ForEach-Object { $_.ChipId })) -join ', '
            throw "Family $($Family.Id) has no VM target for chip '$ChipId'. Known: $known."
        }
        $chosen = $chosen[0]
    }
    $chosenEmulator = $Family.Vm.Emulator
    if ($chosen.ContainsKey('Emulator')) {
        $chosenEmulator = $chosen.Emulator
    }
    [pscustomobject]@{
        ChipId = $chosen.ChipId
        Profile = $chosen.Profile
        Port = [int]$chosen.Port
        Emulator = $chosenEmulator
    }
}

# Every chip a family's mode matrix has to cover.
function Get-V9xFamilyVmChipIds {
    param([Parameter(Mandatory = $true)]$Family)
    # Filter the nulls rather than trusting Count: @($null) has one element in
    # PowerShell, so a family declaring no Vm.Targets - which a single-chip
    # family is not required to - would fall through to the per-target branch
    # and dereference $null. vbe was the first family with none.
    $targets = @($Family.Vm.Targets | Where-Object { $_ })
    if ($targets.Count -eq 0) {
        return @(@(@($Family.Chips) | ForEach-Object { $_.Id })[0])
    }
    @($targets | ForEach-Object { $_.ChipId })
}

function Import-V9xFamily {
    param(
        [Parameter(Mandatory = $true)][string]$RepoRoot,
        [Parameter(Mandatory = $true)][string]$Id
    )

    $path = Join-Path (Get-V9xFamilyRoot -RepoRoot $RepoRoot) "$Id\family.psd1"
    if (-not (Test-Path -LiteralPath $path)) {
        $known = (Get-V9xFamilyIds -RepoRoot $RepoRoot) -join ', '
        throw "Unknown family '$Id'. Known families: $known."
    }
    $family = Import-PowerShellDataFile -LiteralPath $path
    Test-V9xFamilyManifest -Family $family -Id $Id -RepoRoot $RepoRoot
    $family['ManifestPath'] = $path
    $family
}

function Get-V9xFamilies {
    param([Parameter(Mandatory = $true)][string]$RepoRoot)

    $families = @(Get-V9xFamilyIds -RepoRoot $RepoRoot | ForEach-Object {
        Import-V9xFamily -RepoRoot $RepoRoot -Id $_
    })

    # A PCI ID may name exactly one family. Two families claiming the same
    # device would give Windows two matching INF models and make which driver
    # installs a coin toss.
    #
    # Aliases are in scope here for the same reason their chips are - they
    # produce model lines and scan entries indistinguishable from a chip's - so
    # this also catches a chip and an alias colliding inside one family.
    $owners = @{}
    foreach ($family in $families) {
        foreach ($entry in @(Get-V9xFamilyPciEntries -Family $family)) {
            $key = "{0}:{1}" -f $entry.VendorId, $entry.DeviceId
            $owner = "family '$($family.Id)'"
            if ($entry.IsAlias) {
                $owner += " (alias of chip '$($entry.ChipId)')"
            }
            if ($owners.ContainsKey($key)) {
                throw ("PCI ID $key is claimed by both $($owners[$key]) and " +
                       "$owner.")
            }
            $owners[$key] = $owner
        }
        foreach ($revEntry in @(Get-V9xFamilyRevisionModels -Family $family)) {
            $key = "{0}:{1}:{2}" -f $revEntry.VendorId, $revEntry.DeviceId, $revEntry.Revision
            $owner = ("family '$($family.Id)' chip '$($revEntry.ChipId)' " +
                      "revision $($revEntry.Revision)")
            if ($owners.ContainsKey($key)) {
                throw ("PCI revision $key is claimed by both $($owners[$key]) and " +
                       "$owner.")
            }
            $owners[$key] = $owner
        }
    }

    # A manual-select description may name exactly one model, for the same
    # reason: it is the only thing distinguishing that entry in the Have Disk
    # list, and it has no hardware ID to fall back on. Two identical entries
    # there - or one colliding with a chip's own DeviceDesc - would make the
    # pick a coin toss for a human instead of for Windows.
    #
    # Chip and alias descriptions are checked against each other too, which
    # they were not while a family had one model line per chip and the set was
    # small enough to read. Aliases multiply the models, and two identical
    # descriptions in one [Models] section is a Have Disk list with two
    # indistinguishable rows.
    $descriptions = @{}
    foreach ($family in $families) {
        foreach ($entry in @(Get-V9xFamilyPciEntries -Family $family)) {
            $owner = "family '$($family.Id)' chip '$($entry.ChipId)'"
            if ($entry.IsAlias) {
                $owner = "family '$($family.Id)' chip '$($entry.ChipId)' alias $($entry.DeviceId)"
            }
            if ($descriptions.ContainsKey($entry.DeviceDesc)) {
                throw ("Model description '$($entry.DeviceDesc)' in $owner is " +
                       "already used by $($descriptions[$entry.DeviceDesc]).")
            }
            $descriptions[$entry.DeviceDesc] = $owner
        }
        # One description for the whole revision model, however many REV_
        # ids share the line. A second model, or a chip, may not reuse it.
        $namedRevisionModel = @{}
        foreach ($revEntry in @(Get-V9xFamilyRevisionModels -Family $family)) {
            if ($namedRevisionModel.ContainsKey($revEntry.DeviceDesc)) {
                continue
            }
            $namedRevisionModel[$revEntry.DeviceDesc] = $true
            $owner = ("family '$($family.Id)' chip '$($revEntry.ChipId)' " +
                      "revision model")
            if ($descriptions.ContainsKey($revEntry.DeviceDesc)) {
                throw ("Model description '$($revEntry.DeviceDesc)' in $owner is " +
                       "already used by $($descriptions[$revEntry.DeviceDesc]).")
            }
            $descriptions[$revEntry.DeviceDesc] = $owner
        }
    }
    foreach ($family in $families) {
        if ($family.Inf -isnot [hashtable] -or -not $family.Inf.ContainsKey('ManualSelect')) {
            continue
        }
        $description = $family.Inf.ManualSelect.Description
        if ($descriptions.ContainsKey($description)) {
            throw ("Manual-select model description '$description' in family " +
                   "'$($family.Id)' is already used by " +
                   "$($descriptions[$description]).")
        }
        $descriptions[$description] = "family '$($family.Id)' manual-select model"
    }
    $families
}

# Every PCI id the family owns, chips and their aliases alike, in the order the
# INF, the 16-bit device table and the backend registry all use: each chip
# followed by its own aliases.
#
# One definition, because four consumers derive from it and a chip-only view is
# the wrong answer in all of them - an alias the INF binds but the backend
# registry does not know would install and then fail to enable.
function Test-V9xChipClassOnly {
    param([Parameter(Mandatory = $true)]$Chip)
    ($Chip -is [hashtable] -and $Chip.ContainsKey('ClassOnly') -and
     $Chip.ClassOnly -eq $true)
}

# The chips that claim a PCI id: every chip but a ClassOnly one.
function Get-V9xFamilyPciChips {
    param([Parameter(Mandatory = $true)]$Family)
    @(@($Family.Chips) | Where-Object { -not (Test-V9xChipClassOnly -Chip $_) })
}

function Get-V9xFamilyPciEntries {
    param([Parameter(Mandatory = $true)]$Family)

    $entries = [System.Collections.Generic.List[object]]::new()
    foreach ($chip in @(Get-V9xFamilyPciChips -Family $Family)) {
        $entries.Add([pscustomobject]@{
            ChipId = $chip.Id
            VendorId = $chip.VendorId
            DeviceId = $chip.DeviceId
            Name = $chip.Name
            DeviceDesc = $chip.DeviceDesc
            IsAlias = $false
        })
        foreach ($alias in @($chip.Aliases | Where-Object { $_ })) {
            $entries.Add([pscustomobject]@{
                ChipId = $chip.Id
                VendorId = $chip.VendorId
                DeviceId = $alias.DeviceId
                Name = $alias.Name
                DeviceDesc = $alias.DeviceDesc
                IsAlias = $true
                MeasuredOn = if ($alias.ContainsKey('MeasuredOn')) { $alias.MeasuredOn } else { $null }
            })
        }
    }
    $entries
}

# PCI revision lines for Have Disk. Not scan entries and not backend rows:
# the device id is already claimed by the chip. One object per revision.
function Get-V9xFamilyRevisionModels {
    param([Parameter(Mandatory = $true)]$Family)

    $entries = [System.Collections.Generic.List[object]]::new()
    foreach ($chip in @($Family.Chips)) {
        foreach ($model in @($chip.RevisionModels | Where-Object { $_ })) {
            foreach ($rev in @($model.Revisions)) {
                $entries.Add([pscustomobject]@{
                    ChipId = $chip.Id
                    VendorId = $chip.VendorId
                    DeviceId = $chip.DeviceId
                    Revision = $rev
                    Name = $model.Name
                    DeviceDesc = $model.DeviceDesc
                })
            }
        }
    }
    $entries
}

function Get-V9xFamilyHardwareIds {
    param([Parameter(Mandatory = $true)]$Family)
    @(@(Get-V9xFamilyPciEntries -Family $Family) | ForEach-Object {
        "PCI\VEN_{0}&DEV_{1}" -f $_.VendorId, $_.DeviceId
    } | Sort-Object -Unique)
}

function Get-V9xFamilyRequiredPatterns {
    param([Parameter(Mandatory = $true)]$Family)
    @(@(@($Family.Chips) | ForEach-Object { @($_.Audit.Required) }) +
      @($Family.Audit.RequiredInstructions)) | Sort-Object -Unique
}

# Which of a family's required patterns are specific enough to convict another
# family of running its code.
#
# Not all of them are. A chip's signature is a SEQUENCE - select a register,
# then set a bit in it - and only the part that names the register identifies
# anything. `or al,8` is a byte OR that any code can contain, and on
# 2026-09-16 the Intel image contained one: `s6 |= S6_DEPTH_WRITE_ENABLE`
# compiles to exactly that dword and exactly that instruction, and the gate
# convicted the Intel driver of executing the ViRGE's CR53 MMIO unlock.
#
# The manifest already anticipated half of this - its comment explains why the
# patterns carry \b anchors - but anchoring narrows the false-positive surface
# rather than removing it. A generic instruction stays generic when anchored.
#
# So a chip may mark required patterns as NotDistinctive: still required in its
# own object, where the sequence as a whole is what is being asserted, and not
# propagated as a conviction of anyone else.
function Get-V9xFamilyDistinctivePatterns {
    param([Parameter(Mandatory = $true)]$Family)
    $generic = @(@($Family.Chips) |
        ForEach-Object { @($_.Audit.NotDistinctive) } |
        Where-Object { $_ })
    @(Get-V9xFamilyRequiredPatterns -Family $Family |
        Where-Object { $_ -notin $generic })
}

# Every other family's DISTINCTIVE signatures become this family's forbidden
# set, minus anything this family legitimately produces. Adding a family
# therefore strengthens every existing family's audit with no script edit.
function Get-V9xFamilyForbiddenPatterns {
    param(
        [Parameter(Mandatory = $true)]$Family,
        [Parameter(Mandatory = $true)]$AllFamilies
    )

    $own = @(Get-V9xFamilyRequiredPatterns -Family $Family)
    $foreign = @(@($AllFamilies) |
        Where-Object { $_.Id -ne $Family.Id } |
        ForEach-Object { Get-V9xFamilyDistinctivePatterns -Family $_ })
    @(@($foreign + @($Family.Audit.ForbiddenInstructions) +
        @(@($Family.Chips) | ForEach-Object { @($_.Audit.Forbidden) })) |
        Where-Object { $_ -notin $own } | Sort-Object -Unique)
}

# Within a family, one chip's object must not carry a sibling chip's
# signatures. Used by the per-chip-object audit layer from phase 8 on.
function Get-V9xChipForbiddenPatterns {
    param(
        [Parameter(Mandatory = $true)]$Family,
        [Parameter(Mandatory = $true)]$Chip,
        [Parameter(Mandatory = $true)]$AllFamilies
    )

    $own = @($Chip.Audit.Required)
    $siblings = @(@($Family.Chips) |
        Where-Object { $_.Id -ne $Chip.Id } |
        ForEach-Object { @($_.Audit.Required) })
    @(@($siblings +
        @(Get-V9xFamilyForbiddenPatterns -Family $Family -AllFamilies $AllFamilies)) |
        Where-Object { $_ -notin $own } | Sort-Object -Unique)
}

function Get-V9xFamilyModeRegistryEntries {
    param([Parameter(Mandatory = $true)]$Chip)
    @(@($Chip.Modes) | ForEach-Object {
        [pscustomobject]@{
            Key = "MODES\{0}\{1},{2}" -f $_.BitsPerPixel, $_.Width, $_.Height
            RefreshRate = $_.RefreshRate
        }
    })
}

# The identity of a mode for set comparison: the four fields the manifest
# schema requires of every mode entry.
function Get-V9xModeKey {
    param([Parameter(Mandatory = $true)]$Mode)
    '{0},{1},{2},{3}' -f $Mode.BitsPerPixel, $Mode.Width, $Mode.Height,
        $Mode.RefreshRate
}

# The mode list a family's manual-select INF model advertises, or @() when the
# family declares no Inf.ManualSelect.
#
# The list is derived, never declared, and both the emitter and Assert-V9xInf
# call this one helper so they cannot disagree about it. Two narrowings apply:
#
#   * the intersection of every chip's Modes, in the first chip's order. A
#     model line with no hardware ID can be picked over any card in the family,
#     so it may only offer what every chip in the family serves.
#   * only modes that fit ManualSelect.VideoMemoryBytes. The arithmetic is
#     exact rather than approximate because test_mode_pitches_are_packed
#     (tests\host\test_hw16_modes.c) already proves every s3 mode is packed
#     linear, so width * height * bpp/8 is the whole frame. A registry mode the
#     driver refuses at Enable fails at the next boot with only a stage code -
#     the fit is checked here, before the install, instead.
function Get-V9xFamilyManualSelectModes {
    param([Parameter(Mandatory = $true)]$Family)

    if ($Family.Inf -isnot [hashtable] -or -not $Family.Inf.ContainsKey('ManualSelect')) {
        return @()
    }
    $budget = [int64]$Family.Inf.ManualSelect.VideoMemoryBytes
    $chips = @($Family.Chips)
    $keySets = @($chips | ForEach-Object {
        $set = @{}
        foreach ($mode in @($_.Modes)) {
            $set[(Get-V9xModeKey -Mode $mode)] = $true
        }
        $set
    })
    @(@($chips[0].Modes) | Where-Object {
        $key = Get-V9xModeKey -Mode $_
        $shared = $true
        foreach ($set in $keySets) {
            if (-not $set.ContainsKey($key)) { $shared = $false }
        }
        $bytes = [int64]$_.Width * [int64]$_.Height * [int64]$_.BitsPerPixel / 8
        $shared -and $bytes -le $budget
    })
}
