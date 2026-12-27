#include "core/pipeline.h"
#include "core/huks_signer.h"
#include <atomic>
#include <cmath>
#include <memory>
#include <napi/native_api.h>

namespace {
struct Environment { std::atomic<bool> alive{true}, busy{false}; };
struct Job {
    std::shared_ptr<Environment> owner;
    napi_async_work work = nullptr;
    napi_deferred deferred = nullptr;
    napi_threadsafe_function progress = nullptr;
    dock::GenerateOptions options;
    dock::GenerateReport report;
    std::optional<std::string> fingerprint;
    bool fingerprintOnly = false;
    std::string stage, message;
    int code = 0;
};
void checked(napi_status status) { dock::require(status == napi_ok, "NAPI", "native bridge operation failed", 90001); }
napi_value string(napi_env env, const std::string& value) { napi_value out; checked(napi_create_string_utf8(env, value.c_str(), value.size(), &out)); return out; }
napi_value number(napi_env env, double value) { napi_value out; checked(napi_create_double(env, value, &out)); return out; }
void set(napi_env env, napi_value target, const char* key, napi_value value) { checked(napi_set_named_property(env, target, key, value)); }
std::string stringValue(napi_env env, napi_value value) {
    napi_valuetype type; checked(napi_typeof(env, value, &type)); dock::require(type == napi_string, "INPUT", "path must be a string");
    size_t size = 0; checked(napi_get_value_string_utf8(env, value, nullptr, 0, &size)); dock::require(size > 0 && size < 4096, "INPUT", "path length is invalid");
    std::string out(size + 1, '\0'); checked(napi_get_value_string_utf8(env, value, out.data(), out.size(), &size)); out.resize(size); dock::require(out.find('\0') == std::string::npos, "INPUT", "path contains NUL"); return out;
}
napi_value property(napi_env env, napi_value object, const char* key) { napi_value value; checked(napi_get_named_property(env, object, key, &value)); return value; }
napi_value error(napi_env env, const std::string& stage, int code, const std::string& message) {
    napi_value out; checked(napi_create_error(env, nullptr, string(env, message), &out)); set(env, out, "stage", string(env, stage)); set(env, out, "code", number(env, code)); return out;
}
napi_value report(napi_env env, const dock::GenerateReport& r) {
    napi_value out; checked(napi_create_object(env, &out));
    for (auto pair : {std::pair<const char*, const std::string*>{"outputApkPath",&r.outputApkPath}, {"packageName",&r.packageName}, {"versionCode",&r.versionCode}, {"versionName",&r.versionName}, {"helperDexMode",&r.helperDexMode}, {"certificateSha256",&r.certificateSha256}, {"inputSha256",&r.inputSha256}, {"outputSha256",&r.outputSha256}}) set(env,out,pair.first,string(env,*pair.second));
    set(env,out,"patchedActivities",number(env,r.patchedActivities)); set(env,out,"patchedApplication",number(env,r.patchedApplication)); set(env,out,"trackedEntryCount",number(env,r.trackedEntryCount)); set(env,out,"nativeLibrariesPreserved",number(env,r.nativeLibrariesPreserved));
    set(env,out,"manifestBytes",number(env,static_cast<double>(r.manifestBytes))); set(env,out,"protectedEntryCount",number(env,r.protectedEntryCount));
    set(env,out,"elapsedMs",number(env,r.elapsedMs)); napi_value verified; checked(napi_get_boolean(env,r.v2Verified,&verified)); set(env,out,"v2Verified",verified);
    napi_value manifestVerified; checked(napi_get_boolean(env,r.manifestVerified,&manifestVerified)); set(env,out,"manifestVerified",manifestVerified);
    set(env,out,"manifestSha256",string(env,r.manifestSha256)); set(env,out,"protectedContentSha256",string(env,r.protectedContentSha256)); napi_value skip; checked(napi_get_boolean(env,r.skipNativeLibraries,&skip)); set(env,out,"skipNativeLibraries",skip); return out;
}
void deliverProgress(napi_env env, napi_value callback, void* context, void* data) {
    std::unique_ptr<dock::ProgressEvent> event(static_cast<dock::ProgressEvent*>(data));
    auto* owner = static_cast<std::shared_ptr<Environment>*>(context);
    if (!env || !callback || !(*owner)->alive.load()) return;
    try {
        napi_value value; checked(napi_create_object(env,&value)); set(env,value,"step",number(env,event->step)); set(env,value,"totalSteps",number(env,event->totalSteps)); set(env,value,"percent",number(env,event->percent)); set(env,value,"message",string(env,event->message)); napi_value receiver; checked(napi_get_undefined(env,&receiver));
        napi_status status = napi_call_function(env,receiver,callback,1,&value,nullptr);
        if (status == napi_pending_exception) { napi_value ignored; napi_get_and_clear_last_exception(env,&ignored); }
    } catch (...) { /* A disposed UI callback cannot invalidate a signed artifact. */ }
}
void finalizeProgress(napi_env, void* data, void*) { delete static_cast<std::shared_ptr<Environment>*>(data); }
void execute(napi_env, void* data) {
    auto& job = *static_cast<Job*>(data);
    try {
        if (job.fingerprintOnly) job.fingerprint = dock::signerFingerprint(job.options.certStoragePath);
        else job.report = dock::generatePatchedApk(job.options, [&](const dock::ProgressEvent& event) {
            if (!job.progress || !job.owner->alive.load()) return;
            auto copy = std::make_unique<dock::ProgressEvent>(event);
            if (napi_call_threadsafe_function(job.progress,copy.get(),napi_tsfn_nonblocking) == napi_ok) copy.release();
        });
    } catch (const dock::Error& e) { job.stage=e.stage; job.code=e.code; job.message=e.what(); }
      catch (const std::exception& e) { job.stage="IO"; job.code=90002; job.message=e.what(); }
      catch (...) { job.stage="NAPI"; job.code=90003; job.message="unexpected native failure"; }
    if (job.progress) napi_release_threadsafe_function(job.progress,napi_tsfn_release);
}
void complete(napi_env env, napi_status status, void* data) {
    std::unique_ptr<Job> job(static_cast<Job*>(data));
    if (!job->fingerprintOnly) job->owner->busy.store(false);
    if (!env || !job->owner->alive.load()) return;
    try {
        if (status != napi_ok && job->message.empty()) { job->stage="NAPI"; job->code=90004; job->message="native work cancelled"; }
        if (!job->message.empty()) checked(napi_reject_deferred(env,job->deferred,error(env,job->stage,job->code,job->message)));
        else if (job->fingerprintOnly) { napi_value value; if (job->fingerprint) value=string(env,*job->fingerprint); else checked(napi_get_null(env,&value)); checked(napi_resolve_deferred(env,job->deferred,value)); }
        else checked(napi_resolve_deferred(env,job->deferred,report(env,job->report)));
    } catch (...) { /* Environment teardown may make the deferred unavailable. */ }
    napi_delete_async_work(env,job->work);
}
napi_value launch(napi_env env, napi_callback_info info, bool fingerprintOnly) {
    napi_value promise; napi_deferred deferred; if (napi_create_promise(env,&deferred,&promise) != napi_ok) return nullptr;
    auto job = std::make_unique<Job>(); job->deferred=deferred; job->fingerprintOnly=fingerprintOnly; bool busyOwned=false;
    try {
        void* context=nullptr; checked(napi_get_instance_data(env,&context)); dock::require(context != nullptr,"NAPI","native environment is unavailable"); job->owner=*static_cast<std::shared_ptr<Environment>*>(context);
        napi_value args[2]; size_t argc=2; checked(napi_get_cb_info(env,info,&argc,args,nullptr,nullptr)); dock::require(argc >= 1,"INPUT","options are required");
        if (fingerprintOnly) job->options.certStoragePath=stringValue(env,args[0]);
        else {
            napi_valuetype type; checked(napi_typeof(env,args[0],&type)); dock::require(type==napi_object,"INPUT","options must be an object");
            job->options.inputApkPath=stringValue(env,property(env,args[0],"inputApkPath")); job->options.outputApkPath=stringValue(env,property(env,args[0],"outputApkPath")); job->options.workDirPath=stringValue(env,property(env,args[0],"workDirPath")); job->options.certStoragePath=stringValue(env,property(env,args[0],"certStoragePath"));
            napi_value ratio=property(env,args[0],"ratioTenths"); checked(napi_typeof(env,ratio,&type)); dock::require(type==napi_number,"INPUT","ratioTenths must be a number"); double value; checked(napi_get_value_double(env,ratio,&value)); dock::require(std::isfinite(value)&&value==std::floor(value)&&value>=0&&value<=999,"INPUT","ratioTenths must be an integer in 0..999"); job->options.ratioTenths=static_cast<int>(value);
            napi_value helper=property(env,args[0],"runtimeHelperDex"); bool buffer=false; checked(napi_is_arraybuffer(env,helper,&buffer)); dock::require(buffer,"INPUT","runtimeHelperDex must be ArrayBuffer"); void* data=nullptr; size_t length=0; checked(napi_get_arraybuffer_info(env,helper,&data,&length)); dock::require(data&&length>=112&&length<=dock::kChunk,"INPUT","runtime helper size invalid"); auto* bytes=static_cast<uint8_t*>(data); job->options.runtimeHelperDex.assign(bytes,bytes+length);
            bool hasSkip=false; checked(napi_has_named_property(env,args[0],"skipNativeLibraries",&hasSkip)); if (hasSkip) { napi_value skip=property(env,args[0],"skipNativeLibraries"); checked(napi_typeof(env,skip,&type)); dock::require(type==napi_boolean,"INPUT","skipNativeLibraries must be boolean"); checked(napi_get_value_bool(env,skip,&job->options.skipNativeLibraries)); }
            bool expected=false; dock::require(job->owner->busy.compare_exchange_strong(expected,true),"INPUT","one generation operation is already running",10005); busyOwned=true;
            if (argc > 1) { checked(napi_typeof(env,args[1],&type)); dock::require(type==napi_function||type==napi_undefined,"INPUT","onProgress must be a function"); if (type==napi_function) {
                auto owner=std::make_unique<std::shared_ptr<Environment>>(job->owner); checked(napi_create_threadsafe_function(env,args[1],nullptr,string(env,"APK Dock progress"),128,1,owner.get(),finalizeProgress,owner.get(),deliverProgress,&job->progress)); owner.release();
            } }
        }
        checked(napi_create_async_work(env,nullptr,string(env,fingerprintOnly?"APK identity":"APK generation"),execute,complete,job.get(),&job->work)); checked(napi_queue_async_work(env,job->work)); job.release();
    } catch (const dock::Error& e) {
        if (busyOwned) job->owner->busy.store(false); if (job->progress) napi_release_threadsafe_function(job->progress,napi_tsfn_abort); if (job->work) napi_delete_async_work(env,job->work); napi_reject_deferred(env,deferred,error(env,e.stage,e.code,e.what()));
    } catch (const std::exception& e) {
        if (busyOwned) job->owner->busy.store(false); if (job->progress) napi_release_threadsafe_function(job->progress,napi_tsfn_abort); if (job->work) napi_delete_async_work(env,job->work); napi_reject_deferred(env,deferred,error(env,"NAPI",90005,e.what()));
    }
    return promise;
}
napi_value generate(napi_env env,napi_callback_info info) { return launch(env,info,false); }
napi_value fingerprint(napi_env env,napi_callback_info info) { return launch(env,info,true); }
void finalizeEnvironment(napi_env,void* data,void*) { auto* owner=static_cast<std::shared_ptr<Environment>*>(data); (*owner)->alive.store(false); delete owner; }
napi_value init(napi_env env,napi_value exports) {
    auto owner=std::make_unique<std::shared_ptr<Environment>>(std::make_shared<Environment>()); checked(napi_set_instance_data(env,owner.get(),finalizeEnvironment,nullptr)); owner.release();
    napi_property_descriptor methods[]={{"generatePatchedApk",nullptr,generate,nullptr,nullptr,nullptr,napi_default,nullptr},{"getSignerCertificateFingerprint",nullptr,fingerprint,nullptr,nullptr,nullptr,napi_default,nullptr}}; checked(napi_define_properties(env,exports,2,methods)); return exports;
}
// SDK 26 C ABI registration; no legacy ArkTS API is used.
napi_module module={1,0,nullptr,init,"apk_dock_engine",nullptr,{0}};
}
extern "C" __attribute__((constructor)) void registerApkDockEngine() { napi_module_register(&module); }
