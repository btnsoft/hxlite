package sys.io;

import haxe.io.Bytes;
import haxe.io.Eof;

class Process {
	public var stdout(default, null):haxe.io.Input;
	public var stderr(default, null):haxe.io.Input;
	public var stdin(default, null):haxe.io.Output;

	var proc:Dynamic;

	public function new(cmd:String, ?args:Array<String>, ?detached:Bool):Void {
		if (detached) throw "Detached process is not supported on this platform";
		proc = OpenFiles.startProcess(cmd, args);
		stdout = new ProcessInput(proc, false);
		stderr = new ProcessInput(proc, true);
		stdin = new ProcessOutput(proc);
	}

	public function getPid():Int return OpenFiles.processPid(proc);

	public function exitCode(block:Bool = true):Null<Int> {
		if (!block) throw "Non blocking exitCode() not supported on this platform";
		return OpenFiles.waitProcess(proc);
	}

	public function close():Void OpenFiles.closeProcess(proc);
	public function kill():Void OpenFiles.killProcess(proc);
}

/* Each stream keeps the native resource alive independently of its Process. */
private class ProcessInput extends haxe.io.Input {
	var proc:Dynamic;
	var error:Bool;
	var byte = Bytes.alloc(1);

	public function new(proc:Dynamic, error:Bool) {
		this.proc = proc;
		this.error = error;
	}

	override public function readByte():Int {
		readBytes(byte, 0, 1);
		return byte.get(0);
	}

	override public function readBytes(b:Bytes, pos:Int, len:Int):Int {
		var count = OpenFiles.readProcess(proc, b.raw(), pos, len, error);
		if (count <= 0) throw new Eof();
		return count;
	}
}

private class ProcessOutput extends haxe.io.Output {
	var proc:Dynamic;
	var byte = Bytes.alloc(1);

	public function new(proc:Dynamic) this.proc = proc;

	override public function writeByte(c:Int):Void {
		byte.set(0, c);
		writeBytes(byte, 0, 1);
	}

	override public function writeBytes(b:Bytes, pos:Int, len:Int):Int {
		var count = OpenFiles.writeProcess(proc, b.raw(), pos, len);
		if (count < 0 || (len > 0 && count == 0)) throw new Eof();
		return count;
	}

	override public function close():Void OpenFiles.closeProcessInput(proc);
}
