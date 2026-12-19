# -*- coding: utf-8 -*-
"""
生成 Keil MDK5 工程文件（MDK-ARM/FM_Monitor.uvprojx）与分散加载文件。
用脚本生成而不是手抄，是为了保证"文件列表 / 头文件路径"与源码目录永远一致。
"""
import io
import os

ROOT = r"D:\A_Projects\WORK\Word\FM_Monitor"
OUT_UV = os.path.join(ROOT, "MDK-ARM", "FM_Monitor.uvprojx")
OUT_SCT = os.path.join(ROOT, "MDK-ARM", "FM_Monitor.sct")

INCLUDE_PATHS = [
    r"..\Core\Inc",
    r"..\Port",
    r"..\BSP",
    r"..\MID",
    r"..\ThirdParty\CMSIS",
    r"..\ThirdParty\StdPeriph\inc",
    r"..\ThirdParty\FreeRTOS\include",
    r"..\ThirdParty\FreeRTOS\portable\ARM_CM3",
]

DEFINES = "USE_STDPERIPH_DRIVER,STM32F10X_MD,HSE_VALUE=8000000"

def scan_c(subdir):
    """自动扫描某目录下的 .c（路径相对 MDK-ARM），按文件名排序。

    这里原来是手写的文件清单，结果后来新增了 app_report.c 和 bsp_sdcard.c
    忘记加进来，Keil 编译时直接报 undefined symbol。
    改成扫描后，以后再加 .c 文件不会再漏。"""
    d = os.path.join(ROOT, subdir)
    out = []
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".c") and fn != "syscalls.c":
            out.append("..\\%s\\%s" % (subdir.replace("/", "\\"), fn))
    return out


GROUPS = [
    ("Core", scan_c("Core/Src")),
    ("Port", scan_c("Port")),
    ("BSP", scan_c("BSP")),
    ("MID", scan_c("MID")),
    ("Startup", [
        r"..\ThirdParty\CMSIS\startup_arm\startup_stm32f10x_md.s",
    ]),
    ("CMSIS", [
        r"..\ThirdParty\CMSIS\system_stm32f10x.c",
    ]),
    ("StdPeriph", [
        r"..\ThirdParty\StdPeriph\src\misc.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_rcc.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_gpio.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_usart.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_i2c.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_spi.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_adc.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_tim.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_flash.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_dma.c",
        r"..\ThirdParty\StdPeriph\src\stm32f10x_iwdg.c",
    ]),
    ("FreeRTOS", [
        r"..\ThirdParty\FreeRTOS\tasks.c",
        r"..\ThirdParty\FreeRTOS\queue.c",
        r"..\ThirdParty\FreeRTOS\list.c",
        r"..\ThirdParty\FreeRTOS\timers.c",
        r"..\ThirdParty\FreeRTOS\event_groups.c",
        r"..\ThirdParty\FreeRTOS\stream_buffer.c",
        r"..\ThirdParty\FreeRTOS\portable\ARM_CM3\port.c",
        r"..\ThirdParty\FreeRTOS\portable\MemMang\heap_4.c",
    ]),
]

HEAD = """<?xml version="1.0" encoding="UTF-8" standalone="no" ?>
<Project xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="project_projx.xsd">

  <SchemaVersion>2.1</SchemaVersion>

  <Header>### uVision Project, (C) Keil Software</Header>

  <Targets>
    <Target>
      <TargetName>FM_Monitor</TargetName>
      <ToolsetNumber>0x4</ToolsetNumber>
      <ToolsetName>ARM-ADS</ToolsetName>
      <pCCUsed>6190000::V6.19::ARMCLANG</pCCUsed>
      <uAC6>1</uAC6>
      <TargetOption>
        <TargetCommonOption>
          <Device>STM32F103C8</Device>
          <Vendor>STMicroelectronics</Vendor>
          <PackID>Keil.STM32F1xx_DFP.2.4.1</PackID>
          <PackURL>http://www.keil.com/pack/</PackURL>
          <Cpu>IRAM(0x20000000,0x5000) IROM(0x8000000,0xE000) CPUTYPE("Cortex-M3") CLOCK(12000000) ELITTLE</Cpu>
          <FlashUtilSpec></FlashUtilSpec>
          <StartupFile></StartupFile>
          <FlashDriverDll>UL2CM3(-S0 -C0 -P0 -FD20000000 -FC1000 -FN1 -FF0STM32F10x_128 -FS08000000 -FL010000 -FP0($$Device:STM32F103C8$Flash\\STM32F10x_128.FLM))</FlashDriverDll>
          <DeviceId>0</DeviceId>
          <RegisterFile>$$Device:STM32F103C8$Device\\Include\\stm32f10x.h</RegisterFile>
          <MemoryEnv></MemoryEnv>
          <Cmp></Cmp>
          <Asm></Asm>
          <Linker></Linker>
          <OHString></OHString>
          <InfinionOptionDll></InfinionOptionDll>
          <SLE66CMisc></SLE66CMisc>
          <SLE66AMisc></SLE66AMisc>
          <SLE66LinkerMisc></SLE66LinkerMisc>
          <SFDFile>$$Device:STM32F103C8$SVD\\STM32F103xx.svd</SFDFile>
          <bCustSvd>0</bCustSvd>
          <UseEnv>0</UseEnv>
          <BinPath></BinPath>
          <IncludePath></IncludePath>
          <LibPath></LibPath>
          <RegisterFilePath></RegisterFilePath>
          <DBRegisterFilePath></DBRegisterFilePath>
          <TargetStatus>
            <Error>0</Error>
            <ExitCodeStop>0</ExitCodeStop>
            <ButtonStop>0</ButtonStop>
            <NotGenerated>0</NotGenerated>
            <InvalidFlash>1</InvalidFlash>
          </TargetStatus>
          <OutputDirectory>.\\Objects\\</OutputDirectory>
          <OutputName>FM_Monitor</OutputName>
          <CreateExecutable>1</CreateExecutable>
          <CreateLib>0</CreateLib>
          <CreateHexFile>1</CreateHexFile>
          <DebugInformation>1</DebugInformation>
          <BrowseInformation>1</BrowseInformation>
          <ListingPath>.\\Listings\\</ListingPath>
          <HexFormatSelection>1</HexFormatSelection>
          <Merge32K>0</Merge32K>
          <CreateBatchFile>0</CreateBatchFile>
          <BeforeCompile>
            <RunUserProg1>0</RunUserProg1>
            <RunUserProg2>0</RunUserProg2>
            <UserProg1Name></UserProg1Name>
            <UserProg2Name></UserProg2Name>
            <UserProg1Dos16Mode>0</UserProg1Dos16Mode>
            <UserProg2Dos16Mode>0</UserProg2Dos16Mode>
            <nStopU1X>0</nStopU1X>
            <nStopU2X>0</nStopU2X>
          </BeforeCompile>
          <BeforeMake>
            <RunUserProg1>0</RunUserProg1>
            <RunUserProg2>0</RunUserProg2>
            <UserProg1Name></UserProg1Name>
            <UserProg2Name></UserProg2Name>
            <UserProg1Dos16Mode>0</UserProg1Dos16Mode>
            <UserProg2Dos16Mode>0</UserProg2Dos16Mode>
            <nStopB1X>0</nStopB1X>
            <nStopB2X>0</nStopB2X>
          </BeforeMake>
          <AfterMake>
            <RunUserProg1>0</RunUserProg1>
            <RunUserProg2>0</RunUserProg2>
            <UserProg1Name></UserProg1Name>
            <UserProg2Name></UserProg2Name>
            <UserProg1Dos16Mode>0</UserProg1Dos16Mode>
            <UserProg2Dos16Mode>0</UserProg2Dos16Mode>
            <nStopA1X>0</nStopA1X>
            <nStopA2X>0</nStopA2X>
          </AfterMake>
          <SelectedForBatchBuild>0</SelectedForBatchBuild>
          <SVCSIdString></SVCSIdString>
        </TargetCommonOption>
        <CommonProperty>
          <UseCPPCompiler>0</UseCPPCompiler>
          <RVCTCodeConst>0</RVCTCodeConst>
          <RVCTZI>0</RVCTZI>
          <RVCTOtherData>0</RVCTOtherData>
          <ModuleSelection>0</ModuleSelection>
          <IncludeInBuild>1</IncludeInBuild>
          <AlwaysBuild>0</AlwaysBuild>
          <GenerateAssemblyFile>0</GenerateAssemblyFile>
          <AssembleAssemblyFile>0</AssembleAssemblyFile>
          <PublicsOnly>0</PublicsOnly>
          <StopOnExitCode>3</StopOnExitCode>
          <CustomArgument></CustomArgument>
          <IncludeLibraryModules></IncludeLibraryModules>
          <ComprImg>1</ComprImg>
        </CommonProperty>
        <DllOption>
          <SimDllName>SARMCM3.DLL</SimDllName>
          <SimDllArguments> -REMAP -MPU</SimDllArguments>
          <SimDlgDll>DCM.DLL</SimDlgDll>
          <SimDlgDllArguments>-pCM3</SimDlgDllArguments>
          <TargetDllName>SARMCM3.DLL</TargetDllName>
          <TargetDllArguments> -MPU</TargetDllArguments>
          <TargetDlgDll>TCM.DLL</TargetDlgDll>
          <TargetDlgDllArguments>-pCM3</TargetDlgDllArguments>
        </DllOption>
        <Utilities>
        <Flash1>
        <UseTargetDll>1</UseTargetDll>
        <UseExternalTool>0</UseExternalTool>
        <RunIndependent>0</RunIndependent>
        <UpdateFlashBeforeDebugging>1</UpdateFlashBeforeDebugging>
        <Capability>1</Capability>
        <DriverSelection>4101</DriverSelection>
        </Flash1>
        <bUseTDR>1</bUseTDR>
        <Flash2>BIN\\UL2V8M.DLL</Flash2>
        <Flash3></Flash3>
        <Flash4></Flash4>
        <pFcarmOut></pFcarmOut>
        <pFcarmGrp></pFcarmGrp>
        <pFcArmRoot></pFcArmRoot>
        <FcArmLst>0</FcArmLst>
        </Utilities>
        <TargetArmAds>
          <ArmAdsMisc>
            <GenerateListings>0</GenerateListings>
            <asHll>1</asHll>
            <asAsm>1</asAsm>
            <asMacX>1</asMacX>
            <asSyms>1</asSyms>
            <asFals>1</asFals>
            <asDbgD>1</asDbgD>
            <asForm>1</asForm>
            <ldLst>0</ldLst>
            <ldmm>1</ldmm>
            <ldXref>1</ldXref>
            <BigEnd>0</BigEnd>
            <AdsALst>1</AdsALst>
            <AdsACrf>1</AdsACrf>
            <AdsANop>0</AdsANop>
            <AdsANot>0</AdsANot>
            <AdsLLst>1</AdsLLst>
            <AdsLmap>1</AdsLmap>
            <AdsLcgr>1</AdsLcgr>
            <AdsLsym>1</AdsLsym>
            <AdsLszi>1</AdsLszi>
            <AdsLtoi>1</AdsLtoi>
            <AdsLsun>1</AdsLsun>
            <AdsLven>1</AdsLven>
            <AdsLsxf>1</AdsLsxf>
            <RvctClst>0</RvctClst>
            <GenPPlst>0</GenPPlst>
            <AdsCpuType>"Cortex-M3"</AdsCpuType>
            <RvctDeviceName></RvctDeviceName>
            <mOS>0</mOS>
            <uocRom>0</uocRom>
            <uocRam>0</uocRam>
            <hadIROM>1</hadIROM>
            <hadIRAM>1</hadIRAM>
            <hadXRAM>0</hadXRAM>
            <uocXRam>0</uocXRam>
            <RvdsVP>0</RvdsVP>
            <RvdsMve>0</RvdsMve>
            <RvdsCdeCp>0</RvdsCdeCp>
            <nBranchProt>0</nBranchProt>
            <hadIRAM2>0</hadIRAM2>
            <hadIROM2>0</hadIROM2>
            <StupSel>8</StupSel>
            <useUlib>0</useUlib>
            <EndSel>0</EndSel>
            <uLtcg>0</uLtcg>
            <nSecure>0</nSecure>
            <RoSelD>3</RoSelD>
            <RwSelD>3</RwSelD>
            <CodeSel>0</CodeSel>
            <OptFeed>0</OptFeed>
            <NoZi1>0</NoZi1>
            <NoZi2>0</NoZi2>
            <NoZi3>0</NoZi3>
            <NoZi4>0</NoZi4>
            <NoZi5>0</NoZi5>
            <Ro1Chk>0</Ro1Chk>
            <Ro2Chk>0</Ro2Chk>
            <Ro3Chk>0</Ro3Chk>
            <Ir1Chk>1</Ir1Chk>
            <Ir2Chk>0</Ir2Chk>
            <Ra1Chk>0</Ra1Chk>
            <Ra2Chk>0</Ra2Chk>
            <Ra3Chk>0</Ra3Chk>
            <Im1Chk>1</Im1Chk>
            <Im2Chk>0</Im2Chk>
            <OnChipMemories>
              <Ocm1><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm1>
              <Ocm2><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm2>
              <Ocm3><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm3>
              <Ocm4><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm4>
              <Ocm5><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm5>
              <Ocm6><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></Ocm6>
              <IRAM><Type>0</Type><StartAddress>0x20000000</StartAddress><Size>0x5000</Size></IRAM>
              <IROM><Type>1</Type><StartAddress>0x8000000</StartAddress><Size>0xE000</Size></IROM>
              <XRAM><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></XRAM>
              <OCR_RVCT1><Type>1</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT1>
              <OCR_RVCT2><Type>1</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT2>
              <OCR_RVCT3><Type>1</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT3>
              <OCR_RVCT4><Type>1</Type><StartAddress>0x8000000</StartAddress><Size>0xE000</Size></OCR_RVCT4>
              <OCR_RVCT5><Type>1</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT5>
              <OCR_RVCT6><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT6>
              <OCR_RVCT7><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT7>
              <OCR_RVCT8><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT8>
              <OCR_RVCT9><Type>0</Type><StartAddress>0x20000000</StartAddress><Size>0x5000</Size></OCR_RVCT9>
              <OCR_RVCT10><Type>0</Type><StartAddress>0x0</StartAddress><Size>0x0</Size></OCR_RVCT10>
            </OnChipMemories>
            <RvctStartVector></RvctStartVector>
          </ArmAdsMisc>
          <Cads>
            <interw>1</interw>
            <Optim>2</Optim>
            <oTime>0</oTime>
            <SplitLS>0</SplitLS>
            <OneElfS>1</OneElfS>
            <Strict>0</Strict>
            <EnumInt>0</EnumInt>
            <PlainCh>0</PlainCh>
            <Ropi>0</Ropi>
            <Rwpi>0</Rwpi>
            <wLevel>2</wLevel>
            <uThumb>0</uThumb>
            <uSurpInc>0</uSurpInc>
            <uC99>1</uC99>
            <uGnu>1</uGnu>
            <useXO>0</useXO>
            <v6Lang>4</v6Lang>
            <v6LangP>4</v6LangP>
            <vShortEn>1</vShortEn>
            <vShortWch>1</vShortWch>
            <v6Lto>0</v6Lto>
            <v6WtE>0</v6WtE>
            <v6Rtti>0</v6Rtti>
            <VariousControls>
              <MiscControls></MiscControls>
              <Define>%DEFINES%</Define>
              <Undefine></Undefine>
              <IncludePath>%INCLUDE%</IncludePath>
            </VariousControls>
          </Cads>
          <Aads>
            <interw>1</interw>
            <Ropi>0</Ropi>
            <Rwpi>0</Rwpi>
            <thumb>1</thumb>
            <SplitLS>0</SplitLS>
            <SwStkChk>0</SwStkChk>
            <NoWarn>0</NoWarn>
            <uSurpInc>0</uSurpInc>
            <useXO>0</useXO>
            <ClangAsOpt>1</ClangAsOpt>
            <VariousControls>
              <MiscControls></MiscControls>
              <Define></Define>
              <Undefine></Undefine>
              <IncludePath></IncludePath>
            </VariousControls>
          </Aads>
          <LDads>
            <umfTarg>0</umfTarg>
            <Ropi>0</Ropi>
            <Rwpi>0</Rwpi>
            <noStLib>0</noStLib>
            <RepFail>1</RepFail>
            <useFile>0</useFile>
            <TextAddressRange>0x08000000</TextAddressRange>
            <DataAddressRange>0x20000000</DataAddressRange>
            <pXoBase></pXoBase>
            <ScatterFile>..\\MDK-ARM\\FM_Monitor.sct</ScatterFile>
            <IncludeLibs></IncludeLibs>
            <IncludeLibsPath></IncludeLibsPath>
            <Misc></Misc>
            <LinkerInputFile></LinkerInputFile>
            <DisabledWarnings></DisabledWarnings>
          </LDads>
        </TargetArmAds>
      </TargetOption>
"""

TAIL = """    </Target>
  </Targets>
</Project>
"""


def build_groups():
    out = ["      <Groups>"]
    for name, files in GROUPS:
        out.append("        <Group>")
        out.append("          <GroupName>%s</GroupName>" % name)
        out.append("          <Files>")
        for f in files:
            fn = os.path.basename(f)
            out.append("            <File>")
            out.append("              <FileName>%s</FileName>" % fn)
            out.append("              <FileType>%d</FileType>" %
                       (1 if f.endswith(".c") else 2))
            out.append("              <FilePath>%s</FilePath>" % f)
            out.append("            </File>")
        out.append("          </Files>")
        out.append("        </Group>")
    out.append("      </Groups>")
    return "\n".join(out)


SCT = """; *****************************************************************************
; FM_Monitor 分散加载文件（Keil AC6 用；GCC 用 STM32F103C8Tx_FLASH.ld）
;
; 0x08000000 ~ 0x0800DFFF  56KB  程序区
; 0x0800E000 ~ 0x0800FFFF   8KB  数据区（白名单 A/B 页 + 环形日志），不放进任何段，
;                               这样链接器不会把代码/常量塞进去，相当于给数据区上了锁。
; *****************************************************************************
LR_IROM1 0x08000000 0x0000E000  {
  ER_IROM1 0x08000000 0x0000E000  {
   *.o (RESET, +First)
   *(InRoot$$Sections)
   .ANY (+RO)
   .ANY (+XO)
  }
  RW_IRAM1 0x20000000 0x00005000  {
   .ANY (+RW +ZI)
  }
}
"""


def main():
    os.makedirs(os.path.dirname(OUT_UV), exist_ok=True)
    text = HEAD.replace("%DEFINES%", DEFINES)
    text = text.replace("%INCLUDE%", ";".join(INCLUDE_PATHS))
    text += build_groups() + "\n" + TAIL
    io.open(OUT_UV, "w", encoding="utf-8", newline="\n").write(text)

    io.open(OUT_SCT, "w", encoding="utf-8", newline="\r\n").write(SCT)

    # 校验 XML 合法性
    import xml.etree.ElementTree as ET
    ET.parse(OUT_UV)
    n = sum(len(f) for _, f in GROUPS)
    print("OK  uvprojx 写了 %d 个文件，%d 个分组" % (n, len(GROUPS)))
    print("OK  sct:", OUT_SCT)


if __name__ == "__main__":
    main()
