package haxe.macro;

import haxe.macro.Expr;

/* Abilities of the target; hxlite describes its own virtual machine with the values of eval. */
typedef PlatformConfig = {
	final staticTypeSystem:Bool;
	final sys:Bool;
	final capturePolicy:CapturePolicy;
	final padNulls:Bool;
	final addFinalReturn:Bool;
	final overloadFunctions:Bool;
	final canSkipNonNullableArgument:Bool;
	final reservedTypePaths:Array<TypePath>;
	final supportsFunctionEquality:Bool;
	final usesUtf16:Bool;
	final thisBeforeSuper:Bool;
	final supportsThreads:Bool;
	final supportsUnicode:Bool;
	final supportsRestArgs:Bool;
	final exceptions:ExceptionsConfig;
	final scoping:VarScopingConfig;
	final supportsAtomics:Bool;
}

/* How closures see variables that change. */
enum CapturePolicy { None; WrapRef; LoopVars; }

typedef VarScopingConfig = {final scope:VarScope; final flags:Array<VarScopingFlags>;}

enum VarScope { FunctionScope; BlockScope; }

enum VarScopingFlags {
	VarHoisting;
	NoShadowing;
	NoCatchVarShadowing;
	ReserveCurrentTopLevelSymbol;
	ReserveAllTopLevelSymbols;
	ReserveAllTypesFlat;
	ReserveNames(names:Array<String>);
	SwitchCasesNoBlocks;
}

typedef ExceptionsConfig = {
	final nativeThrows:Array<TypePath>;
	final nativeCatches:Array<TypePath>;
	final avoidWrapping:Bool;
	final wildcardCatch:TypePath;
	final baseThrow:TypePath;
}
