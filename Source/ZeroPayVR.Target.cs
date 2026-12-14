// Fill out your copyright notice in the Description page of Project Settings.

using UnrealBuildTool;
using System.Collections.Generic;

public class ZeroPayVRTarget : TargetRules
{
    public ZeroPayVRTarget(TargetInfo Target) : base(Target)
    {

        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("ZeroPayVR");

        bUseLoggingInShipping = true ;

        /*
         * This is our Steam App ID.
         * # Define in both server and client targets
         */
        ProjectDefinitions.Add("UE_PROJECT_STEAMSHIPPINGID=3764610");

        // Keep AI / MCP / agentic editor tooling out of packaged games (Win64 + Quest).
        ZeroPayVREditorOnlyTooling.Apply(this);
    }
}

/// <summary>
/// UE 5.9 enables Unreal MCP, All Toolsets and Unreal Assistant by default at engine level. Several of these
/// plugins have Runtime modules (e.g. ModelContextProtocol, ToolsetRegistry, InputToolset, PerfToolset), so
/// without this they would be compiled, staged and loaded in packaged game and dedicated server builds.
///
/// DisablePlugins is honoured by UBT for monolithic targets (UEBuildTarget.SetupPlugins), recorded in the
/// target receipt used for staging, and compiled into the runtime plugin manager (UBT_TARGET_DISABLED_PLUGINS).
/// The Editor target is deliberately untouched so MCP and its toolsets remain available during development.
///
/// The list covers the AI/MCP entry points and every toolset/agent plugin they pull in. Gameplay plugins that
/// AllToolsets depends on (GameplayAbilities, GameFeatures, CommonUI, ...) are NOT listed: they simply stop
/// being pulled in, which matches the plugin set ZeroPayVR shipped with under UE 5.5.
/// </summary>
public static class ZeroPayVREditorOnlyTooling
{
    public static readonly string[] Plugins = new string[]
    {
        // MCP server / Unreal Assistant / toolset framework
        "ModelContextProtocol", "AIAssistant", "AllToolsets", "ToolsetRegistry",
        "MCPClientToolset", "ShellToolset", "FileSystemToolset",
        "AgentCapability", "AgentPluginToolset", "DataflowAgent", "MutableAgentSkills", "GraphDsl",
        // Individual toolsets aggregated by AllToolsets
        "AIModuleToolset", "AnimationAssistantToolset", "AnimBlueprintToolset", "AutomationTestToolset",
        "BlueprintToolsets", "ChaosClothAssetToolset", "CheatsToolset", "CommonUIToolset",
        "ConfigSettingsToolset", "ConversationToolset", "DataRegistryToolset", "EditorToolset",
        "GameFeaturesToolset", "GameplayTagsToolset", "GASToolsets", "InputToolset", "LiveCodingToolset",
        "MediaToolset", "MetaSoundToolset", "MovieRenderPipelineToolset", "MVVMToolset", "NavMeshToolset",
        "NiagaraToolsets", "PCGToolset", "PerfToolset", "PhysicsToolsets", "PluginToolset",
        "RewindDebuggerToolset", "SceneCaptureToolset", "SlateInspectorToolset", "StateTreeToolset",
        "TextureGraphToolset", "WidgetStaticAnalysisToolset", "WorldConditionsToolset",
        // UI automation helpers used by the toolsets / AI tools
        "WidgetExecutor", "WidgetFinder", "WidgetHelper", "SlateDebugger",
    };

    public static void Apply(TargetRules Target)
    {
        if (Target.Type == TargetType.Editor || Target.Type == TargetType.Program)
        {
            return;
        }

        Target.DisablePlugins.AddRange(Plugins);

        // Fail the build (rather than silently re-enabling) if another enabled plugin ever depends on one of these.
        Target.CppCompileWarningSettings.DisablePluginsConflictWarningLevel = WarningLevel.Error;
    }
}
