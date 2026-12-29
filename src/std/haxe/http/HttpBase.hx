package haxe.http;

import haxe.io.Bytes;

/* A request: what to send, and what is called with the answer. */
class HttpBase {
	public var url:String;
	public var responseData(get, never):Null<String>;
	public var responseBytes(default, null):Null<Bytes>;

	var responseAsString:Null<String>;
	var postData:Null<String>;
	var postBytes:Null<Bytes>;
	var headers:Array<{name:String, value:String}> = [];
	var params:Array<{name:String, value:String}> = [];
	/* to tell whether somebody listens */
	final emptyOnData:String->Void;

	public function new(url:String) {
		this.url = url;
		emptyOnData = onData;
	}
	static function put(list:Array<{name:String, value:String}>, name:String, value:String) {
		for (i in 0...list.length) if (list[i].name == name) {
			list[i] = {name: name, value: value};
			return;
		}
		list.push({name: name, value: value});
	}
	public function setHeader(name:String, value:String) put(headers, name, value);
	public function addHeader(header:String, value:String) headers.push({name: header, value: value});
	public function setParameter(name:String, value:String) put(params, name, value);
	public function addParameter(name:String, value:String) params.push({name: name, value: value});
	public function setPostData(data:Null<String>) {
		postData = data;
		postBytes = null;
	}
	public function setPostBytes(data:Null<Bytes>) {
		postBytes = data;
		postData = null;
	}
	public function request(?post:Bool):Void throw new haxe.exceptions.NotImplementedException();

	public dynamic function onData(data:String) {}
	public dynamic function onBytes(data:Bytes) {}
	public dynamic function onError(msg:String) {}
	public dynamic function onStatus(status:Int) {}

	function hasOnData():Bool return !Reflect.compareMethods(onData, emptyOnData);
	function success(data:Bytes) {
		responseBytes = data;
		responseAsString = null;
		if (hasOnData()) onData(responseData);
		onBytes(responseBytes);
	}
	function get_responseData() {
		if (responseAsString == null && responseBytes != null) responseAsString = responseBytes.toString();
		return responseAsString;
	}
}
