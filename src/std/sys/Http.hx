package sys;

import haxe.io.Bytes;
import sys.net.Host;
import sys.net.Socket;

/* Builds the request and reads the answer; the bytes travel through a socket, which the caller can give
 * to customRequest. The sockets of hxlite itself are not supported, so request reports that through onError. */
class Http extends haxe.http.HttpBase {
	public static var PROXY:{host:String, port:Int, auth:{user:String, pass:String}} = null;

	public var noShutdown:Bool;
	public var cnxTimeout:Float = 10;
	public var responseHeaders:Map<String, String>;

	/* every value of the headers that came more than once */
	var repeated:Map<String, Array<String>> = [];
	var file:{param:String, filename:String, io:haxe.io.Input, size:Int, mimeType:String};

	public function new(url:String) super(url);

	public override function request(?post:Bool) {
		var answer = new haxe.io.BytesOutput(), before = onError, failed = false;
		onError = msg -> {
			responseBytes = answer.getBytes();
			failed = true;
			onError = before;
			onError(msg);
		};
		customRequest(post || postBytes != null || postData != null, answer);
		if (!failed) success(answer.getBytes());
	}
	@:noCompletion @:deprecated("Use fileTransfer instead")
	inline public function fileTransfert(argname:String, filename:String, file:haxe.io.Input, size:Int, mimeType = "application/octet-stream")
		fileTransfer(argname, filename, file, size, mimeType);
	public function fileTransfer(argname:String, filename:String, file:haxe.io.Input, size:Int, mimeType = "application/octet-stream")
		this.file = {param: argname, filename: filename, io: file, size: size, mimeType: mimeType};

	public function customRequest(post:Bool, api:haxe.io.Output, ?sock:Socket, ?method:String) {
		responseAsString = null;
		responseBytes = null;
		var parts = ~/^(https?:\/\/)?([a-zA-Z\.0-9_-]+)(:[0-9]+)?(.*)$/;
		if (!parts.match(url)) {
			onError("Invalid URL");
			return;
		}
		var secure = parts.matched(1) == "https://", host = parts.matched(2), port = parts.matched(3), path = parts.matched(4);
		var number = port == null || port == "" ? (secure ? 443 : 80) : Std.parseInt(port.substr(1));
		try {
			if (sock == null) {
				if (secure) throw "UNSUPPORTED: https needs more than the standard C library";
				sock = new Socket();
				sock.setTimeout(cnxTimeout);
			}
			var head = new haxe.io.BytesOutput(), boundary = "";
			var body = file != null ? form(boundary = [for (_ in 0...38) Std.random(10)].join("")) : [for (p in params) StringTools.urlEncode(p.name) + "=" + StringTools.urlEncode(p.value)].join("&");
			if (file != null) post = true;
			if (path.charAt(0) != "/") path = "/" + path;
			head.writeString((method != null ? method : post ? "POST" : "GET") + " ");
			if (PROXY != null) head.writeString("http://" + host + (number != 80 ? ":" + number : ""));
			head.writeString(path);
			if (!post && params.length > 0) head.writeString((path.indexOf("?") >= 0 ? "&" : "?") + body);
			head.writeString(" HTTP/1.1\r\nHost: " + host + "\r\n");
			if (postData != null) {
				postBytes = Bytes.ofString(postData);
				postData = null;
			}
			var last = "\r\n--" + boundary + "--";
			if (postBytes != null) head.writeString("Content-Length: " + postBytes.length + "\r\n");
			else if (post && body != "") {
				if (file != null) head.writeString("Content-Type: multipart/form-data; boundary=" + boundary + "\r\n");
				else if (!Lambda.exists(headers, h -> h.name == "Content-Type")) head.writeString("Content-Type: application/x-www-form-urlencoded\r\n");
				head.writeString("Content-Length: " + (Bytes.ofString(body).length + (file != null ? file.size + last.length : 0)) + "\r\n");
			}
			head.writeString("Connection: close\r\n");
			for (h in headers) head.writeString(h.name + ": " + h.value + "\r\n");
			head.writeString("\r\n");
			if (postBytes != null) head.write(postBytes);
			else if (post) head.writeString(body);
			if (PROXY != null) sock.connect(new Host(PROXY.host), PROXY.port);
			else sock.connect(new Host(host), number);
			sock.output.write(head.getBytes());
			if (file != null) {
				sock.output.write(file.io.read(file.size));
				sock.output.writeString(last);
			}
			answer(sock, api);
			sock.close();
		} catch (e:Dynamic) {
			try sock.close() catch (_:Dynamic) {}
			onError(Std.string(e));
		}
	}
	/* The fields before the content of the file. */
	function form(boundary:String):String {
		var b = new StringBuf();
		for (p in params) b.add('--$boundary\r\nContent-Disposition: form-data; name="${p.name}"\r\n\r\n${p.value}\r\n');
		b.add('--$boundary\r\nContent-Disposition: form-data; name="${file.param}"; filename="${file.filename}"\r\nContent-Type: ${file.mimeType}\r\n\r\n');
		return b.toString();
	}
	static function line(i:haxe.io.Input):String {
		var s = i.readLine();
		return StringTools.rtrim(s);
	}
	function answer(sock:Socket, api:haxe.io.Output) {
		var i = sock.input, status = Std.parseInt(line(i).split(" ")[1]);
		if (status == null || status == 0) throw "Response status error";
		responseHeaders = [];
		repeated = [];
		var size:Null<Int> = null, chunked = false, s;
		while ((s = line(i)) != "") {
			var at = s.indexOf(": "), name = at < 0 ? s : s.substr(0, at), value = at < 0 ? "" : StringTools.trim(s.substr(at + 2));
			if (responseHeaders.exists(name)) {
				if (!repeated.exists(name)) repeated[name] = [responseHeaders[name]];
				repeated[name].push(value);
			}
			responseHeaders[name] = value;
			switch (name.toLowerCase()) {
				case "content-length": size = Std.parseInt(value);
				case "transfer-encoding": chunked = value.toLowerCase() == "chunked";
			}
		}
		onStatus(status);
		if (chunked) try {
			while (true) {
				var digits = ~/^[0-9A-Fa-f]+/;
				if (!digits.match(line(i))) throw "Invalid chunk";
				var n = Std.parseInt("0x" + digits.matched(0));
				if (n == 0) break;
				api.write(i.read(n));
				line(i);
			}
		} catch (e:haxe.io.Eof) throw "Transfer aborted";
		else if (size == null) {
			if (!noShutdown) sock.shutdown(false, true);
			api.write(i.readAll());
		} else try {
			api.prepare(size);
			api.write(i.read(size));
		} catch (e:haxe.io.Eof) throw "Transfer aborted";
		if (status < 200 || status >= 400) throw "Http Error #" + status;
		api.close();
	}
	public function getResponseHeaderValues(key:String):Null<Array<String>>
		return repeated.exists(key) ? repeated[key] : responseHeaders.exists(key) ? [responseHeaders[key]] : null;

	public static function requestUrl(url:String):String {
		var h = new Http(url), r = null;
		h.onData = d -> r = d;
		h.onError = e -> throw e;
		h.request(false);
		return r;
	}
}
