    .section .edata,"dr"
    .p2align 2
    .long 0, 0
    .short 0, 0
    .rva module_name
    .long 1, 2, 2
    .rva export_addresses, export_names, export_ordinals
export_addresses:
    .rva _AmdPowerXpressRequestHighPerformance, _NvOptimusEnablement
export_names:
    .rva name_amd, name_nv
export_ordinals:
    .short 0, 1
module_name:
    .asciz "gangstar3.exe"
name_amd:
    .asciz "AmdPowerXpressRequestHighPerformance"
name_nv:
    .asciz "NvOptimusEnablement"
