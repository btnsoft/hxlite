package haxe.display;

/* Types and modules as the editor interface describes them. A value that comes in several shapes is a pair of
 * its kind and its arguments; the parameter of the kind is the type of the arguments. */
typedef JsonTodo = Dynamic;
typedef JsonExpr = JsonTodo;
typedef JsonTExpr = JsonTodo;
typedef JsonDoc = Null<String>;
typedef JsonPos = {var file:String; var min:Int; var max:Int;}

/* ---- paths ---- */
enum abstract ImportStatus(Int) { var Imported; var Unimported; var Shadowed; }
typedef JsonPackagePath = {var pack:Array<String>;}
typedef JsonModulePath = JsonPackagePath & {var moduleName:String; var ?importStatus:ImportStatus;}
typedef JsonTypePath = JsonModulePath & {var typeName:String;}
typedef JsonStaticFieldPath = JsonTypePath & {var fieldName:String;}
typedef JsonTypePathWithParams = {var path:JsonTypePath; var params:JsonTypes;}

/* ---- types ---- */
typedef JsonType<T> = {var kind:JsonTypeKind<T>; var args:T;}
typedef JsonTypes = Array<JsonType<Dynamic>>;
enum abstract JsonTypeKind<T>(String) {
	var TMono;
	var TInst:JsonTypeKind<JsonTypePathWithParams>;
	var TEnum:JsonTypeKind<JsonTypePathWithParams>;
	var TType:JsonTypeKind<JsonTypePathWithParams>;
	var TAbstract:JsonTypeKind<JsonTypePathWithParams>;
	var TFun:JsonTypeKind<JsonFunctionSignature>;
	var TAnonymous:JsonTypeKind<JsonAnon>;
	var TDynamic:JsonTypeKind<Null<JsonType<Dynamic>>>;
}
typedef JsonFunctionArgument = {
	var name:String;
	var opt:Bool;
	var t:JsonType<Dynamic>;
	var ?value:{var string:String;};
}
typedef JsonFunctionSignature = {var args:Array<JsonFunctionArgument>; var ret:JsonType<Dynamic>;}
typedef JsonAnon = {var fields:JsonClassFields; var status:JsonAnonStatus<Dynamic>;}
typedef JsonAnonStatus<T> = {var kind:JsonAnonStatusKind<T>; var args:T;}
enum abstract JsonAnonStatusKind<T>(String) {
	var AClosed;
	var AOpened;
	var AConst;
	var AExtend:JsonAnonStatusKind<JsonTypes>;
	var AClassStatics:JsonAnonStatusKind<JsonTypePath>;
	var AEnumStatics:JsonAnonStatusKind<JsonTypePath>;
	var AAbstractStatics:JsonAnonStatusKind<JsonTypePath>;
}
typedef JsonTypeParameter = {var name:String; var constraints:JsonTypes;}
typedef JsonTypeParameters = Array<JsonTypeParameter>;

/* ---- expressions ---- */
typedef JsonBinop<T> = {var kind:JsonBinopKind<T>; var args:T;}
enum abstract JsonBinopKind<T>(String) {
	var OpAdd; var OpMult; var OpDiv; var OpSub; var OpAssign;
	var OpEq; var OpNotEq; var OpGt; var OpGte; var OpLt; var OpLte;
	var OpAnd; var OpOr; var OpXor; var OpBoolAnd; var OpBoolOr;
	var OpShl; var OpShr; var OpUShr; var OpMod;
	var OpAssignOp:JsonBinopKind<JsonBinop<Dynamic>>;
	var OpInterval; var OpArrow; var OpIn; var OpNullCoal;
}
enum abstract JsonUnop(String) { var OpIncrement; var OpDecrement; var OpNot; var OpNeg; var OpNegBits; }
typedef JsonTConstant<T> = {var kind:JsonTConstantKind<T>; var args:T;}
enum abstract JsonTConstantKind<T>(String) {
	var TInt:JsonTConstantKind<String>;
	var TFloat:JsonTConstantKind<String>;
	var TString:JsonTConstantKind<String>;
	var TBool:JsonTConstantKind<Bool>;
	var TNull; var TThis; var TSuper;
}
typedef JsonMetadataEntry = {var name:String; var args:Array<JsonExpr>; var pos:JsonPos;}
typedef JsonMetadata = Array<JsonMetadataEntry>;

/* ---- fields ---- */
typedef JsonVarAccess<T> = {var kind:JsonVarAccessKind<T>; var args:T;}
enum abstract JsonVarAccessKind<T>(String) {
	var AccNormal; var AccNo; var AccNever; var AccResolve; var AccCall; var AccInline;
	var AccRequire:JsonVarAccessKind<{require:String, message:Null<String>}>;
	var AccCtor;
}
enum abstract JsonMethodKind(String) { var MethNormal; var MethInline; var MethDynamic; var MethMacro; }
typedef JsonFieldKind<T> = {var kind:JsonFieldKindKind<T>; var args:T;}
enum abstract JsonFieldKindKind<T>(String) {
	var FVar:JsonFieldKindKind<{read:JsonVarAccess<Dynamic>, write:JsonVarAccess<Dynamic>}>;
	var FMethod:JsonFieldKindKind<JsonMethodKind>;
}
enum abstract JsonClassFieldScope(Int) { var Static; var Member; var Constructor; }
typedef JsonClassField = {
	var name:String;
	var type:JsonType<Dynamic>;
	var isPublic:Bool;
	var isFinal:Bool;
	var isAbstract:Bool;
	var params:JsonTypeParameters;
	var meta:JsonMetadata;
	var kind:JsonFieldKind<Dynamic>;
	var ?expr:{var string:String;};
	var pos:JsonPos;
	var doc:JsonDoc;
	var overloads:JsonClassFields;
	var scope:JsonClassFieldScope;
}
typedef JsonClassFields = Array<JsonClassField>;
typedef JsonClassFieldReference = String;
typedef JsonEnumField = {
	var name:String;
	var type:JsonType<Dynamic>;
	var pos:JsonPos;
	var meta:JsonMetadata;
	var index:Int;
	var doc:JsonDoc;
	var params:JsonTypeParameters;
}
typedef JsonEnumFields = Array<JsonEnumField>;

/* ---- declarations ---- */
typedef JsonClassKind<T> = {var kind:JsonClassKindKind<T>; var args:T;}
enum abstract JsonClassKindKind<T>(String) {
	var KNormal;
	var KTypeParameter:JsonClassKindKind<JsonTypes>;
	var KExtension:JsonClassKindKind<JsonTypePathWithParams>;
	var KExpr:JsonClassKindKind<JsonExpr>;
	var KGeneric;
	var KGenericInstance:JsonClassKindKind<JsonTypePathWithParams>;
	var KMacroType;
	var KAbstractImpl:JsonClassKindKind<JsonTypePath>;
	var KGenericBuild;
	var KModuleFields:JsonClassKindKind<JsonModulePath>;
}
typedef JsonClass = {
	var kind:JsonClassKind<Dynamic>;
	var isInterface:Bool;
	var isExtern:Bool;
	var isFinal:Bool;
	var isAbstract:Bool;
	var superClass:Null<JsonTypePathWithParams>;
	var interfaces:Array<JsonTypePathWithParams>;
	var fields:JsonClassFields;
	var statics:JsonClassFields;
	var constructor:Null<JsonClassField>;
	var init:Null<JsonTExpr>;
	var overrides:Array<JsonClassFieldReference>;
}
typedef JsonEnum = {var constructors:JsonEnumFields; var isExtern:Bool;}
typedef JsonTypedef = {var type:JsonType<Dynamic>;}
typedef JsonAbstractBinop = {var op:JsonBinop<Dynamic>; var field:JsonClassFieldReference;}
typedef JsonAbstractUnop = {var op:JsonUnop; var postFix:Bool; var field:JsonClassFieldReference;}
typedef JsonAbstractCast = {var t:JsonType<Dynamic>; var field:JsonClassFieldReference;}
typedef JsonAbstract = {
	var type:JsonType<Dynamic>;
	var impl:Null<JsonClass>;
	var binops:Array<JsonAbstractBinop>;
	var unops:Array<JsonAbstractUnop>;
	var from:Array<JsonAbstractCast>;
	var to:Array<JsonAbstractCast>;
	var array:JsonClassFields;
	var resolve:Null<JsonClassFieldReference>;
}
enum abstract JsonModuleTypeKind<T>(String) {
	var Class:JsonModuleTypeKind<JsonClass> = "class";
	var Enum:JsonModuleTypeKind<JsonEnum> = "enum";
	var Typedef:JsonModuleTypeKind<JsonTypedef> = "typedef";
	var Abstract:JsonModuleTypeKind<JsonAbstract> = "abstract";
}
typedef JsonModuleType<T> = {
	var pack:Array<String>;
	var name:String;
	var moduleName:String;
	var pos:JsonPos;
	var isPrivate:Bool;
	var params:JsonTypeParameters;
	var meta:JsonMetadata;
	var doc:JsonDoc;
	var kind:JsonModuleTypeKind<T>;
	var args:T;
}
typedef JsonModuleTypes = Array<JsonModuleType<Dynamic>>;
