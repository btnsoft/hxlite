package haxe.macro;

/* What an editor asked the compiler for; None while a program is built. */
enum DisplayMode {
	None;
	Default;
	Definition;
	TypeDefinition;
	Implementation;
	Package;
	Hover;
	References(withDefinition:Bool, findDescendants:Bool, findBase:Bool);
	ModuleSymbols;
	WorkspaceSymbols(filter:String);
	Signature;
}
