package haxe.macro;

/* Syntax tree handed to macros and built by "macro" quotations. */
#if macro
@:coreType abstract Position {}
#else
typedef Position = {var file:String; var min:Int; var max:Int;}
#end

enum StringLiteralKind { DoubleQuotes; SingleQuotes; }
enum Constant {
	CInt(v:String, ?s:String);
	CFloat(f:String, ?s:String);
	CString(s:String, ?kind:StringLiteralKind);
	CIdent(s:String);
	CRegexp(r:String, opt:String);
}
enum Binop {
	OpAdd; OpMult; OpDiv; OpSub; OpAssign; OpEq; OpNotEq; OpGt; OpGte; OpLt; OpLte;
	OpAnd; OpOr; OpXor; OpBoolAnd; OpBoolOr; OpShl; OpShr; OpUShr; OpMod;
	OpAssignOp(op:Binop);
	OpInterval; OpArrow; OpIn; OpNullCoal;
}
enum Unop { OpIncrement; OpDecrement; OpNot; OpNeg; OpNegBits; OpSpread; }
enum EFieldKind { Normal; Safe; }
enum QuoteStatus { Unquoted; Quoted; }
enum FunctionKind { FAnonymous; FNamed(name:String, ?inlined:Bool); FArrow; }

typedef Expr = {var expr:ExprDef; var pos:Position;}
typedef ExprOf<T> = Expr;
typedef Case = {var values:Array<Expr>; var ?guard:Expr; var ?expr:Expr;}
typedef Var = {
	var name:String;
	var ?namePos:Position;
	var ?type:ComplexType;
	var ?expr:Expr;
	var ?isFinal:Bool;
	var ?isStatic:Bool;
	var ?meta:Metadata;
}
typedef Catch = {var name:String; var ?type:ComplexType; var expr:Expr;}
typedef ObjectField = {var field:String; var expr:Expr; var ?quotes:QuoteStatus;}

enum ExprDef {
	EConst(c:Constant);
	EArray(e1:Expr, e2:Expr);
	EBinop(op:Binop, e1:Expr, e2:Expr);
	EField(e:Expr, field:String, ?kind:EFieldKind);
	EParenthesis(e:Expr);
	EObjectDecl(fields:Array<ObjectField>);
	EArrayDecl(values:Array<Expr>);
	ECall(e:Expr, params:Array<Expr>);
	ENew(t:TypePath, params:Array<Expr>);
	EUnop(op:Unop, postFix:Bool, e:Expr);
	EVars(vars:Array<Var>);
	EFunction(kind:Null<FunctionKind>, f:Function);
	EBlock(exprs:Array<Expr>);
	EFor(it:Expr, expr:Expr);
	EIf(econd:Expr, eif:Expr, eelse:Null<Expr>);
	EWhile(econd:Expr, e:Expr, normalWhile:Bool);
	ESwitch(e:Expr, cases:Array<Case>, edef:Null<Expr>);
	ETry(e:Expr, catches:Array<Catch>);
	EReturn(?e:Expr);
	EBreak;
	EContinue;
	EUntyped(e:Expr);
	EThrow(e:Expr);
	ECast(e:Expr, t:Null<ComplexType>);
	EDisplay(e:Expr, displayKind:DisplayKind);
	ETernary(econd:Expr, eif:Expr, eelse:Expr);
	ECheckType(e:Expr, t:ComplexType);
	EMeta(s:MetadataEntry, e:Expr);
	EIs(e:Expr, t:ComplexType);
}
enum DisplayKind { DKCall; DKDot; DKStructure; DKMarked; DKPattern(outermost:Bool); }

enum ComplexType {
	TPath(p:TypePath);
	TFunction(args:Array<ComplexType>, ret:ComplexType);
	TAnonymous(fields:Array<Field>);
	TParent(t:ComplexType);
	TExtend(p:Array<TypePath>, fields:Array<Field>);
	TOptional(t:ComplexType);
	TNamed(n:String, t:ComplexType);
	TIntersection(tl:Array<ComplexType>);
}
typedef TypePath = {var pack:Array<String>; var name:String; var ?params:Array<TypeParam>; var ?sub:String;}
enum TypeParam { TPType(t:ComplexType); TPExpr(e:Expr); }
typedef TypeParamDecl = {
	var name:String;
	var ?constraints:Array<ComplexType>;
	var ?defaultType:Null<ComplexType>;
	var ?params:Array<TypeParamDecl>;
	var ?meta:Metadata;
}
typedef Function = {var args:Array<FunctionArg>; var ?ret:ComplexType; var ?expr:Expr; var ?params:Array<TypeParamDecl>;}
typedef FunctionArg = {var name:String; var ?opt:Bool; var ?type:ComplexType; var ?value:Expr; var ?meta:Metadata;}
typedef MetadataEntry = {var name:String; var ?params:Array<Expr>; var pos:Position;}
typedef Metadata = Array<MetadataEntry>;
typedef Field = {
	var name:String;
	var ?doc:String;
	var ?access:Array<Access>;
	var kind:FieldType;
	var pos:Position;
	var ?meta:Metadata;
}
enum Access { APublic; APrivate; AStatic; AOverride; ADynamic; AInline; AMacro; AFinal; AExtern; AAbstract; AOverload; }
enum FieldType {
	FVar(t:Null<ComplexType>, ?e:Expr);
	FFun(f:Function);
	FProp(get:String, set:String, ?t:ComplexType, ?e:Expr);
}
typedef TypeDefinition = {
	var pack:Array<String>;
	var name:String;
	var ?doc:String;
	var pos:Position;
	var ?meta:Metadata;
	var ?params:Array<TypeParamDecl>;
	var ?isExtern:Bool;
	var kind:TypeDefKind;
	var fields:Array<Field>;
}
enum TypeDefKind {
	TDEnum;
	TDStructure;
	TDClass(?superClass:TypePath, ?interfaces:Array<TypePath>, ?isInterface:Bool, ?isFinal:Bool, ?isAbstract:Bool);
	TDAlias(t:ComplexType);
	TDAbstract(tthis:Null<ComplexType>, ?flags:Array<AbstractFlag>, ?from:Array<ComplexType>, ?to:Array<ComplexType>);
	TDField(kind:FieldType, ?access:Array<Access>);
}
enum AbstractFlag { AbEnum; AbFrom(ct:ComplexType); AbTo(ct:ComplexType); }

class Error extends haxe.Exception {
	public var pos:Position;
	var childErrors:Array<Error>;

	public function new(message:String, pos:Position, ?previous:haxe.Exception) {
		super(message, previous);
		this.pos = pos;
	}
}
enum ImportMode { INormal; IAsName(alias:String); IAll; }
typedef ImportExpr = {var path:Array<{pos:Position, name:String}>; var mode:ImportMode;}
