package haxe.display;

import haxe.display.Position;

/* What an editor and the compiler say to each other. The name of a method carries the types of its
 * parameters and of its answer. */
abstract HaxeRequestMethod<TParams, TResponse>(String) to String {
	public inline function new(method:String) this = method;
}
abstract HaxeNotificationMethod<TParams>(String) to String {
	public inline function new(method:String) this = method;
}

@:publicFields
class Methods {
	/** The first request: what the compiler is able to do. **/
	static inline var Initialize = new HaxeRequestMethod<InitializeParams, InitializeResult>("initialize");
}
typedef InitializeParams = {
	final ?supportsResolve:Bool;
	/** Paths with dots that are left out of the class paths and of completion at the top level. **/
	final ?exclude:Array<String>;
	final ?maxCompletionItems:Int;
}
typedef InitializeResult = Response<{
	final protocolVersion:Version;
	final haxeVersion:Version;
	final methods:Array<String>;
}>;
typedef Version = {
	final major:Int;
	final minor:Int;
	final patch:Int;
	final ?pre:String;
	final ?build:String;
}

typedef Response<T> = {
	final ?result:T;
	/** When it was sent, in seconds since 1970. **/
	final ?timestamp:Float;
	/** Only when times were asked for. **/
	final ?timers:Timer;
}
typedef Timer = {
	final name:String;
	final time:Float;
	final ?path:String;
	final ?info:String;
	final ?calls:Int;
	final ?percentTotal:Float;
	final ?percentParent:Float;
	final ?children:Array<Timer>;
}
typedef HaxeResponseErrorData = Array<{
	var severity:HaxeResponseErrorSeverity;
	var ?location:Location;
	var message:String;
}>;
enum abstract HaxeResponseErrorSeverity(Int) { var Error = 1; var Warning; var Hint; }
typedef FileParams = {var file:FsPath;}
enum NoData {}
