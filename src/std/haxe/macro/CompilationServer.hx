package haxe.macro;

/* What a server keeping modules between builds may skip. */
enum abstract ModuleCheckPolicy(Int) {
	var NoCheckFileTimeModification = 0;
	var CheckFileContentModification = 1;
	var NoCheckDependencies = 2;
	var NoCheckShadowing = 3;
	var Retype = 4;
}

enum abstract ContextOptions(Int) {
	var NormalContext = 0;
	var MacroContext = 1;
	var NormalAndMacroContext = 2;
}

/* hxlite reads every module anew for each build, so there is no cache these could change. */
class CompilationServer {
	#if (macro || display)
	static public function setModuleCheckPolicy(pathFilters:Array<String>, policy:Array<ModuleCheckPolicy>, ?recursive = true,
		?contextOptions:ContextOptions = NormalContext):Void {}
	static public function invalidateFiles(filePaths:Array<String>):Void {}
	#end
}
