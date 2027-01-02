#
# Copyright (c) 2026, Oracle and/or its affiliates. All rights reserved.
# DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
#
# This code is free software; you can redistribute it and/or modify it
# under the terms of the GNU General Public License version 2 only, as
# published by the Free Software Foundation.
#
# This code is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
# version 2 for more details (a copy is included in the LICENSE file that
# accompanied this code).
#
# You should have received a copy of the GNU General Public License version
# 2 along with this work; if not, write to the Free Software Foundation,
# Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Please contact Oracle, 500 Oracle Parkway, Redwood Shores, CA 94065 USA
# or visit www.oracle.com if you need additional information or have any
# questions.
#

param (
  # Path to input executable file.
  [Parameter(Mandatory=$true)]
  [string]$InputExecutable,

  # Path to file where to save the application manifest extracted from the input executable.
  [Parameter(Mandatory=$true)]
  [string]$OutputManifest
)

$Kernel32MethodDefinitions = @'
[DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
public static extern IntPtr LoadLibraryEx(string lpLibFileName, IntPtr hFile, uint dwFlags);

[DllImport("kernel32.dll", SetLastError = true, EntryPoint = "FindResourceW")]
public static extern IntPtr FindResource(IntPtr hModule, IntPtr lpName, IntPtr lpType);

[DllImport("kernel32.dll", SetLastError = true)]
public static extern uint SizeofResource(IntPtr hModule, IntPtr hResInfo);

[DllImport("kernel32.dll", SetLastError = true)]
public static extern IntPtr LoadResource(IntPtr hModule, IntPtr hResInfo);

[DllImport("kernel32.dll")]
public static extern IntPtr LockResource(IntPtr hResData);
'@
$Kernel32 = Add-Type -MemberDefinition $Kernel32MethodDefinitions -Name 'Kernel32' -Namespace 'Win32' -PassThru

$LOAD_LIBRARY_AS_DATAFILE = 2
$RT_MANIFEST = 24
$CREATEPROCESS_MANIFEST_RESOURCE_ID = 1

$Module = $Kernel32::LoadLibraryEx($InputExecutable, [IntPtr]::Zero, $LOAD_LIBRARY_AS_DATAFILE)
if ($Module -eq [IntPtr]::Zero) {
  Write-Error "Failed to load executable."
  exit 100
}

$Resource = $Kernel32::FindResource($Module, [IntPtr]$CREATEPROCESS_MANIFEST_RESOURCE_ID, [IntPtr]$RT_MANIFEST)
if ($Resource -eq [IntPtr]::Zero) {
  # Executable doesn't have an application manifest. Empty output manifest file.
  $null = New-Item -Force $OutputManifest -ItemType File
} else {
  $Size = $Kernel32::SizeofResource($Module, $Resource)
  $Data = $Kernel32::LockResource($Kernel32::LoadResource($Module, $Resource))
  if ($Size -eq 0 -or $Data -eq [IntPtr]::Zero) {
    Write-Error "Failed to read application manifest."
    exit 100
  }
  $Manifest = New-Object byte[] $Size
  [System.Runtime.InteropServices.Marshal]::Copy($Data, $Manifest, 0, $Size)
  [System.IO.File]::WriteAllBytes($OutputManifest, $Manifest)
}
