package haxe.display;

import haxe.display.JsonModuleTypes;
import haxe.display.Position;
import haxe.display.Protocol;
import haxe.ds.ReadOnlyArray;

/* What an editor asks about a place in the program. */
@:publicFields
class DisplayMethods {
	static inline var Diagnostics = new HaxeRequestMethod<DiagnosticsParams, DiagnosticsResult>("display/diagnostics");
	static inline var Completion = new HaxeRequestMethod<CompletionParams, CompletionResult>("display/completion");
	static inline var CompletionItemResolve = new HaxeRequestMethod<CompletionItemResolveParams, CompletionItemResolveResult>("display/completionItem/resolve");
	static inline var FindReferences = new HaxeRequestMethod<FindReferencesParams, GotoDefinitionResult>("display/references");
	static inline var GotoDefinition = new HaxeRequestMethod<PositionParams, GotoDefinitionResult>("display/definition");
	static inline var GotoImplementation = new HaxeRequestMethod<PositionParams, GotoDefinitionResult>("display/implementation");
	static inline var GotoTypeDefinition = new HaxeRequestMethod<PositionParams, GotoTypeDefinitionResult>("display/typeDefinition");
	static inline var Hover = new HaxeRequestMethod<PositionParams, HoverResult>("display/hover");
	static inline var DeterminePackage = new HaxeRequestMethod<FileParams, DeterminePackageResult>("display/package");
	static inline var SignatureHelp = new HaxeRequestMethod<SignatureHelpParams, SignatureHelpResult>("display/signatureHelp");
	static inline var Metadata = new HaxeRequestMethod<MetadataParams, MetadataResult>("display/metadata");
	static inline var Defines = new HaxeRequestMethod<DefinesParams, DefinesResult>("display/defines");
}
typedef PositionParams = FileParams & {
	/** Counted in characters. **/
	var offset:Int;
	/** The text when it is not the one on disk. **/
	var ?contents:String;
}

/* ---- things that can be named ---- */
typedef DisplayItem<T> = {
	var kind:DisplayItemKind<T>;
	var args:T;
	var ?type:JsonType<Dynamic>;
	var ?index:Int;
}
enum abstract DisplayItemKind<T>(String) {
	var Local:DisplayItemKind<DisplayLocal<Dynamic>>;
	var ClassField:DisplayItemKind<ClassFieldOccurrence<Dynamic>>;
	var EnumField:DisplayItemKind<EnumFieldOccurrence<Dynamic>>;
	var EnumAbstractField:DisplayItemKind<ClassFieldOccurrence<Dynamic>>;
	var Type:DisplayItemKind<DisplayModuleType>;
	var Package:DisplayItemKind<Package>;
	var Module:DisplayItemKind<Module>;
	var Literal:DisplayItemKind<DisplayLiteral<Dynamic>>;
	var Metadata:DisplayItemKind<Metadata>;
	var Keyword:DisplayItemKind<Keyword>;
	var AnonymousStructure:DisplayItemKind<JsonAnon>;
	var Expression:DisplayItemKind<JsonTExpr>;
	var TypeParameter:DisplayItemKind<DisplayModuleTypeParameter>;
	var Define:DisplayItemKind<Define>;
}
typedef DisplayItemOccurrence<T> = {
	var range:Range;
	var item:DisplayItem<T>;
	var ?moduleType:JsonModuleType<Dynamic>;
	var ?moduleTypeFollowed:JsonModuleType<Dynamic>;
}

typedef DisplayLocal<T> = {
	var id:Int;
	var name:String;
	var type:JsonType<T>;
	var origin:LocalOrigin;
	var capture:Bool;
	var ?extra:{var params:Array<JsonTypeParameter>; var expr:JsonExpr;};
	var meta:JsonMetadata;
	var pos:JsonPos;
	var isInline:Bool;
	var isFinal:Bool;
}
enum abstract LocalOrigin(Int) {
	var LocalVariable; var Argument; var ForVariable; var PatternVariable; var CatchVariable; var LocalFunction;
}
/* How a field has to be written at this place. */
typedef FieldResolution = {var isQualified:Bool; var qualifier:String;}
typedef ClassFieldOccurrence<T> = {
	var field:JsonClassField;
	var resolution:FieldResolution;
	var ?origin:ClassFieldOrigin<T>;
}
typedef ClassFieldOrigin<T> = {var kind:ClassFieldOriginKind<T>; var ?args:T;}
enum abstract ClassFieldOriginKind<T>(Int) {
	var Self:ClassFieldOriginKind<JsonModuleType<T>>;
	var StaticImport:ClassFieldOriginKind<JsonModuleType<T>>;
	var Parent:ClassFieldOriginKind<JsonModuleType<T>>;
	var StaticExtension:ClassFieldOriginKind<JsonModuleType<T>>;
	var AnonymousStructure:ClassFieldOriginKind<JsonAnon>;
	var BuiltIn:ClassFieldOriginKind<NoData>;
	var Unknown:ClassFieldOriginKind<NoData>;
}
typedef EnumFieldOccurrence<T> = {
	var field:JsonEnumField;
	var resolution:FieldResolution;
	var ?origin:EnumFieldOrigin<T>;
}
typedef EnumFieldOrigin<T> = {var kind:EnumFieldOriginKind<T>; var ?args:T;}
enum abstract EnumFieldOriginKind<T>(Int) {
	var Self:EnumFieldOriginKind<JsonModuleType<T>>;
	var StaticImport:EnumFieldOriginKind<JsonModuleType<T>>;
}
typedef DisplayModuleType = {
	var path:JsonTypePath;
	var pos:JsonPos;
	var isPrivate:Bool;
	var params:Array<DisplayModuleTypeParameter>;
	var meta:JsonMetadata;
	var doc:JsonDoc;
	var isExtern:Bool;
	var isFinal:Bool;
	var isAbstract:Bool;
	var kind:DisplayModuleTypeKind;
}
enum abstract DisplayModuleTypeKind(Int) {
	var Class; var Interface; var Enum; var Abstract; var EnumAbstract; var TypeAlias; var Struct;
}
typedef DisplayModuleTypeParameter = {
	var name:String;
	var meta:JsonMetadata;
	var constraints:Array<JsonType<Dynamic>>;
}
typedef Package = {var path:JsonPackagePath;}
typedef Module = {var path:JsonModulePath;}
typedef DisplayLiteral<T> = {var name:String;}
enum abstract Literal(String) {
	var Null = "null"; var True = "true"; var False = "false"; var This = "this"; var Trace = "trace";
}
typedef Keyword = {var name:KeywordKind;}
enum abstract KeywordKind(String) to String {
	var Implements = "implements"; var Extends = "extends"; var Function = "function"; var Var = "var"; var If = "if";
	var Else = "else"; var While = "while"; var Do = "do"; var For = "for"; var Break = "break"; var Return = "return";
	var Continue = "continue"; var Switch = "switch"; var Case = "case"; var Default = "default"; var Try = "try";
	var Catch = "catch"; var New = "new"; var Throw = "throw"; var Untyped = "untyped"; var Cast = "cast";
	var Macro = "macro"; var Package = "package"; var Import = "import"; var Using = "using"; var Public = "public";
	var Private = "private"; var Static = "static"; var Extern = "extern"; var Dynamic = "dynamic";
	var Override = "override"; var Overload = "overload"; var Class = "class"; var Interface = "interface";
	var Enum = "enum"; var Abstract = "abstract"; var Typedef = "typedef"; var Final = "final"; var Inline = "inline";
}
typedef Metadata = {
	var name:String;
	var doc:JsonDoc;
	var parameters:Array<String>;
	var platforms:Array<Platform>;
	var targets:Array<MetadataTarget>;
	var internal:Bool;
	var ?origin:String;
	var ?links:Array<String>;
}
typedef Define = {
	var name:String;
	var value:Null<String>;
	var doc:JsonDoc;
	var parameters:Array<String>;
	var platforms:Array<Platform>;
	var links:Array<String>;
	var ?origin:String;
	var ?deprecated:String;
}
enum abstract Platform(String) {
	var Cross = "cross";
	var Js = "js";
	var Lua = "lua";
	var Neko = "neko";
	var Flash = "flash";
	var Php = "php";
	var Cpp = "cpp";
	var Cs = "cs";
	var Java = "java";
	var Python = "python";
	var Hl = "hl";
	var Eval = "eval";
}

/* What a metadata may be written on. */
enum abstract MetadataTarget(String) {
	var Class = "TClass";
	var ClassField = "TClassField";
	var Abstract = "TAbstract";
	var AbstractField = "TAbstractField";
	var Enum = "TEnum";
	var Typedef = "TTypedef";
	var AnyField = "TAnyField";
	var Expr = "TExpr";
	var TypeParameter = "TTypeParameter";
}

/* ---- completion ---- */
typedef CompletionParams = PositionParams & {
	var wasAutoTriggered:Bool;
	/** The metadata whose arguments are wanted as well. **/
	var ?meta:Array<String>;
}
typedef CompletionResult = Response<Null<CompletionResponse<Dynamic, Dynamic>>>;
typedef CompletionResponse<T1, T2> = {
	var items:Array<DisplayItem<T1>>;
	var mode:CompletionMode<T2>;
	var ?replaceRange:Range;
	var ?isIncomplete:Bool;
	var ?filterString:String;
}
typedef CompletionMode<T> = {var kind:CompletionModeKind<T>; var ?args:T;}
enum abstract CompletionModeKind<T>(Int) {
	var Field:CompletionModeKind<FieldCompletionSubject<Dynamic>>;
	var StructureField;
	var Toplevel:CompletionModeKind<ToplevelCompletion<Dynamic>>;
	var Metadata; var TypeHint; var Extends; var Implements;
	var StructExtension:CompletionModeKind<StructExtensionCompletion>;
	var Import; var Using; var New;
	var Pattern:CompletionModeKind<PatternCompletion<Dynamic>>;
	var Override; var TypeRelation; var TypeDeclaration;
}
typedef FieldCompletionSubject<T> = DisplayItemOccurrence<T> & {
	var ?iterator:{var type:JsonType<Dynamic>;};
	var ?keyValueIterator:{var key:JsonType<Dynamic>; var value:JsonType<Dynamic>;};
}
typedef ToplevelCompletion<T> = {
	var ?expectedType:JsonType<T>;
	var ?expectedTypeFollowed:JsonType<T>;
	var ?compatibleTypes:Array<JsonType<Dynamic>>;
}
typedef StructExtensionCompletion = {var isIntersectionType:Bool;}
typedef PatternCompletion<T> = ToplevelCompletion<T> & {var isOutermostPattern:Bool;}
typedef CompletionItemResolveParams = {var index:Int;};
typedef CompletionItemResolveResult = Response<{var item:DisplayItem<Dynamic>;}>;

/* ---- the other questions ---- */
typedef DiagnosticsParams = {
	var ?file:FsPath;
	var ?contents:String;
	var ?fileContents:Array<{file:FsPath, ?contents:String}>;
}
typedef DiagnosticsResult = Response<ReadOnlyArray<{
	var file:FsPath;
	var diagnostics:ReadOnlyArray<Diagnostic<Any>>;
}>>;
typedef FindReferencesParams = PositionParams & {var ?kind:FindReferencesKind;}
enum abstract FindReferencesKind(String) to String {
	/** The very field or type. **/
	var Direct = "direct";
	/** With the fields it overrides and those that override it. **/
	var WithBaseAndDescendants = "withBaseAndDescendants";
	/** With those that override it. **/
	var WithDescendants = "withDescendants";
}
typedef GotoDefinitionResult = Response<Array<Location>>;
typedef GotoTypeDefinitionResult = Response<Array<Location>>;
typedef HoverResult = Response<Null<HoverDisplayItemOccurence<Dynamic>>>;
typedef HoverDisplayItemOccurence<T> = DisplayItemOccurrence<T> & {
	var ?expected:{
		var ?type:JsonType<Dynamic>;
		var ?name:{
			var name:String;
			var kind:HoverExpectedNameKind;
			var ?doc:String;
		};
	};
}
enum abstract HoverExpectedNameKind(Int) { var FunctionArgument; var StructureField; }
typedef DeterminePackageResult = Response<Array<String>>;
typedef SignatureHelpParams = PositionParams & {var wasAutoTriggered:Bool;}
typedef SignatureHelpResult = Response<Null<SignatureItem>>;
typedef SignatureItem = {
	var signatures:Array<SignatureInformation>;
	var activeSignature:Int;
	var activeParameter:Int;
	var kind:SignatureItemKind;
}
typedef SignatureInformation = JsonFunctionSignature & {var ?documentation:String;}
enum abstract SignatureItemKind(Int) { var Call; var ArrayAccess; }
typedef MetadataParams = {var compiler:Bool; var user:Bool;}
typedef MetadataResult = Response<Array<Metadata>>;
typedef DefinesParams = {var compiler:Bool; var user:Bool;}
typedef DefinesResult = Response<Array<Define>>;
