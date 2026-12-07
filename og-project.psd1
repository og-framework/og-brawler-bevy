# SPDX-License-Identifier: BUSL-1.1
# docs/Standin-rationale.md

@{
    SchemaVersion = 1
    Build = @{
        LogDirectory = 'target\ogbuild'
        Steps = @(
            @{
                Name        = 'standin'
                Command     = 'cargo'
                Arguments   = @('build', '-p', 'standin')
                Environment = @{ OGB_SOURCE_ROOT = $null }
            }
        )
    }
    Playtest = @{
        SessionRoot       = 'runs'
        Port              = 7777
        ServerLeadSeconds = 2
        DefaultProfile    = 'default'
        Profiles = @{
            default = @{
                Clients   = 2
                Processes = @(
                    @{
                        Role       = 'Server'
                        Executable = 'target\debug\standin.exe'
                        Arguments  = @('--server', '--port', '{Port}', '--tag', '{Tag}', '--role', '{Name}')
                        Log        = 'Program'
                    }
                    @{
                        Role        = 'Client'
                        Executable  = 'target\debug\standin.exe'
                        Arguments   = @('--client', '--connect', '{Address}:{Port}', '--devices', '--tag', '{Tag}', '--role', '{Name}')
                        Log         = 'Program'
                        PlaceWindow = $true
                    }
                )
            }
            solo = @{
                Extends = 'default'
                Clients = 1
            }
            far = @{
                Extends        = 'default'
                ExtraArguments = @('--terrain-seed', '7', '--spawn-centre', '30007,30010', '--spawn-clearance', '3.06',
                    '--anchor', '29952,0,29952', '--grid-k', '16')
            }
        }
    }
}
