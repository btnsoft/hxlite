package haxe.display;

import haxe.display.Position.Location;
import haxe.display.Position.Range;
import haxe.display.JsonModuleTypes;

/* Something the compiler has to say about a place in a file. */
typedef Diagnostic<T> = {
	var kind:DiagnosticKind<T>;
	var range:Range;
	var severity:DiagnosticSeverity;
	var args:T;
	var relatedInformation:Array<DiagnosticRelatedInformation>;
}
typedef DiagnosticRelatedInformation = {var location:Location; var message:String; var depth:Int;}
enum abstract DiagnosticSeverity(Int) { var Error = 1; var Warning; var Information; var Hint; }
enum abstract DiagnosticKind<T>(Int) from Int to Int {
	final DKUnusedImport:DiagnosticKind<Void>;
	final DKUnresolvedIdentifier:DiagnosticKind<Array<{kind:UnresolvedIdentifierSuggestion, name:String}>>;
	final DKCompilerError:DiagnosticKind<String>;
	final DKRemovableCode:DiagnosticKind<{description:String, range:Range}>;
	final DKParserError:DiagnosticKind<String>;
	final DeprecationWarning:DiagnosticKind<String>;
	final InactiveBlock:DiagnosticKind<Void>;
	final MissingFields:DiagnosticKind<MissingFieldDiagnostics>;
}
enum abstract UnresolvedIdentifierSuggestion(Int) { var UISImport; var UISTypo; }

/* ---- fields a type should have ---- */
typedef MissingFieldDiagnostics = {
	var moduleType:JsonModuleType<Dynamic>;
	var moduleFile:String;
	var entries:Array<MissingFieldDiagnostic>;
}
typedef MissingFieldDiagnostic = {var fields:Array<MissingField>; var cause:MissingFieldCause<Dynamic>;}
typedef MissingField = {
	var field:JsonClassField;
	var type:JsonType<Dynamic>;
	/** False when another interface asked for the same field before. **/
	var unique:Bool;
}
typedef MissingFieldCause<T> = {var kind:MissingFieldCauseKind<T>; var args:T;}
enum abstract MissingFieldCauseKind<T>(String) {
	final AbstractParent:MissingFieldCauseKind<{parent:JsonTypePathWithParams}>;
	final ImplementedInterface:MissingFieldCauseKind<{parent:JsonTypePathWithParams}>;
	final PropertyAccessor:MissingFieldCauseKind<{property:JsonClassField, isGetter:Bool}>;
	final FieldAccess:MissingFieldCauseKind<{}>;
	final FinalFields:MissingFieldCauseKind<{fields:Array<JsonClassField>}>;
}
