package haxe.display;

/** A place in a text; both numbers start at one when the compiler reports them. **/
typedef Position = {
	var line:Int;
	var character:Int;
}

typedef Range = {
	var start:Position;
	var end:Position;
}

typedef Location = {
	var file:FsPath;
	var range:Range;
}
