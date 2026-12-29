package haxe.zip;

enum ExtraField {
	FUnknown(tag:Int, bytes:haxe.io.Bytes);
	FInfoZipUnicodePath(name:String, crc:Int);
	FUtf8;
}

typedef Entry = {
	var fileName:String;
	var fileSize:Int;
	var fileTime:Date;
	var compressed:Bool;
	var dataSize:Int;
	var data:Null<haxe.io.Bytes>;
	var crc32:Null<Int>;
	var ?extraFields:haxe.ds.List<ExtraField>;
}
