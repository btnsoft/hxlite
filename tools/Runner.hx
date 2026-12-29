package tools;

import eval.NativeString;
import eval.luv.File.FileSync;
import eval.luv.Loop;
import eval.luv.Process as Child;
import eval.luv.Process.ProcessOptions;
import eval.luv.Timer;
import tools.Util.Result;

/** Use one libuv loop per command. Blocking exitCode() in eval would also block a Haxe watchdog thread. */
class Runner {
    public static function execute(cmd:Array<String>, cwd:String, env:Map<String,String>, seconds:Int, merge:Bool, base:String):Result {
        var loop = Loop.init().resolve();
        var timer = Timer.init(loop).resolve();
        var stdout = FileSync.open(base+".out",[WRONLY,CREAT,TRUNC],[IRUSR,IWUSR]).resolve();
        var stderr = merge ? stdout : FileSync.open(base+".err",[WRONLY,CREAT,TRUNC],[IRUSR,IWUSR]).resolve();
        var code = -1, expired = false;
        var options:ProcessOptions = {
            workingDirectory:cwd,
            redirect:[Child.inheritFd(1,stdout.toInt()),Child.inheritFd(2,stderr.toInt())],
            onExit:function(child,status,signal) {
                code = signal==0 ? status.toInt() : -signal;
                timer.stop();
                timer.close(()->{});
                child.close(()->{});
            }
        };
        if (env!=null) options.environment = [for (k => v in env) k => (v:NativeString)];
        // libuv expects argv[0] as well. Arguments never pass through a shell.
        var result = Child.spawn(loop,cmd[0],[for (arg in cmd) arg],options);
        FileSync.close(stdout);
        if (!merge) FileSync.close(stderr);
        switch result {
            case Ok(child):
                loop.updateTime();
                timer.start(function() {
                    expired = true;
                    Child.killPid(child.pid(),9);
                },seconds*1000).resolve();
            case Error(_):
                timer.close(()->{});
        }
        loop.run(DEFAULT);
        loop.close();
        if (!result.isOk()) throw "Cannot spawn " + cmd[0] + ": " + Std.string(result);
        if (expired) throw "Timeout after " + seconds + "s: " + cmd.join(" ");
        return {code:code,out:read(base+".out"),err:merge ? "" : read(base+".err")};
    }
}
