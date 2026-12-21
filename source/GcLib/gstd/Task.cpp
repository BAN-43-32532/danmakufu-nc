#include "Task.hpp"
import std;

using namespace gstd;

/**********************************************************
//TaskFunction
**********************************************************/
std::wstring TaskFunction::GetInfoAsString()
{
	return task_->GetInfoAsString();
}

/**********************************************************
//TaskBase
**********************************************************/
TaskBase::TaskBase()
{
	indexTask_ = -1;
	idTask_ = TASK_FREE_ID;
	idTaskGroup_ = TASK_GROUP_FREE_ID;
}
TaskBase::~TaskBase()
{
}

/**********************************************************
//TaskManager
**********************************************************/
TaskManager::TaskManager() = default;
TaskManager::~TaskManager() { Clear(); }
bool TaskManager::_CheckInvalidFunctionDivision(int div) {
  if (queue_.contains(div)) return false;
  std::fputs("Invalid task division\n", stderr);
  return true;
}
void TaskManager::Clear() { queue_.clear(true); }
void TaskManager::ClearTask() { queue_.clear(false); }
void TaskManager::AddTask(ref_count_ptr<TaskBase> task) {
  if (auto index = queue_.add(task)) task->indexTask_ = *index;
}
ref_count_ptr<TaskBase> TaskManager::GetTask(int id) {
  return queue_.find([&](auto& task){ return task->idTask_ == id; });
}
ref_count_ptr<TaskBase> TaskManager::GetTask(const std::type_info& info) {
  return queue_.find([&](auto& task){ return typeid(*task.GetPointer()) == info; });
}
void TaskManager::RemoveTask(TaskBase* ptr) {
  queue_.remove([&](auto& t){ return t.GetPointer()==ptr; },
                [](auto& f, auto& t){ return f->task_ == t; }, true);
}
void TaskManager::RemoveTask(int id) {
  queue_.remove([&](auto& t){ return t->idTask_==id; },
                [](auto& f, auto& t){ return f->task_ == t; }, true);
}
void TaskManager::RemoveTaskGroup(int group) {
  queue_.remove([&](auto& t){ return t->idTaskGroup_==group; },
                [](auto& f, auto& t){ return f->task_ == t; }, false);
}
void TaskManager::RemoveTask(const std::type_info& info) {
  queue_.remove([&](auto& t){ return typeid(*t.GetPointer())==info; },
                [](auto& f, auto& t){ return f->task_ == t; }, false);
}
void TaskManager::RemoveTaskWithoutTypeInfo(std::set<const std::type_info*> keep) {
  queue_.remove([&](auto& t){ return !keep.contains(&typeid(*t.GetPointer())); },
                [](auto& f, auto& t){ return f->task_ == t; }, false);
}
void TaskManager::InitializeFunctionDivision(int div, int count) {
  if (!queue_.create(div,count)) std::fputs("Invalid or duplicate task division\n",stderr);
}
void TaskManager::CallFunction(int div) {
  if (_CheckInvalidFunctionDivision(div)) return;
  queue_.run(div,[](auto& f){ if (f->IsEnable() && !f->IsDelay()) f->Call(); },
             [](auto& f){ f->SetDelay(f->GetDelay()>0 ? f->GetDelay()-1 : 0); });
}
void TaskManager::AddFunction(int div, ref_count_ptr<TaskFunction> f, int priority, int id) {
  if (!_CheckInvalidFunctionDivision(div) && queue_.enqueue({div,priority},f)) f->id_=id;
}
void TaskManager::RemoveFunction(TaskBase* task) {
  queue_.each({},[&](auto& f){ if(f->task_==task) f=ref_count_ptr<TaskFunction>{}; });
}
void TaskManager::RemoveFunction(TaskBase* task, int div, int id) {
  if (!task || _CheckInvalidFunctionDivision(div)) return;
  queue_.each(div,[&](auto& f){
    if(f->id_==id && f->task_!=NULL && f->task_->idTask_==task->idTask_) f=ref_count_ptr<TaskFunction>{};
  });
}
void TaskManager::RemoveFunction(const std::type_info& info) {
  queue_.each({},[&](auto& f){ if(f->task_!=NULL && typeid(*f->task_.GetPointer())==info) f=ref_count_ptr<TaskFunction>{}; });
}
void TaskManager::SetFunctionEnable(bool enabled) {
  queue_.each({},[&](auto& f){ f->bEnable_=enabled; });
}
void TaskManager::SetFunctionEnable(bool enabled,int div) {
  if (!_CheckInvalidFunctionDivision(div)) queue_.each(div,[&](auto& f){ f->bEnable_=enabled; });
}
void TaskManager::SetFunctionEnable(bool enabled,int task,int div) {
  if (auto t=GetTask(task);t!=NULL) SetFunctionEnable(enabled,t.GetPointer(),div);
}
void TaskManager::SetFunctionEnable(bool enabled,int task,int div,int id) {
  if (auto t=GetTask(task);t!=NULL) SetFunctionEnable(enabled,t.GetPointer(),div,id);
}
void TaskManager::SetFunctionEnable(bool enabled,TaskBase* task,int div) {
  if (!_CheckInvalidFunctionDivision(div)) queue_.each(div,[&](auto& f){ if (f->task_==task) f->bEnable_=enabled; });
}
void TaskManager::SetFunctionEnable(bool enabled,TaskBase* task,int div,int id) {
  if (!_CheckInvalidFunctionDivision(div)) queue_.each(div,[&](auto& f){
    if (f->task_==task && f->id_==id) f->bEnable_=enabled;
  });
}
void TaskManager::SetFunctionEnable(bool enabled,const std::type_info& info,int div) {
  if (!_CheckInvalidFunctionDivision(div)) queue_.each(div,[&](auto& f){
    if (f->task_!=NULL && typeid(*f->task_.GetPointer())==info) f->bEnable_=enabled;
  });
}

WorkRenderTaskManager::WorkRenderTaskManager()
{
}
WorkRenderTaskManager::~WorkRenderTaskManager()
{
}
void WorkRenderTaskManager::InitializeFunctionDivision(int maxPriWork, int maxPriRender)
{
	this->TaskManager::InitializeFunctionDivision(DIV_FUNC_WORK, maxPriWork);
	this->TaskManager::InitializeFunctionDivision(DIV_FUNC_RENDER, maxPriRender);
}
void WorkRenderTaskManager::CallWorkFunction()
{
	CallFunction(DIV_FUNC_WORK);
}
void WorkRenderTaskManager::AddWorkFunction(ref_count_ptr<TaskFunction> func, int pri, int idFunc)
{
	if(func==NULL) return;
	func->SetDelay(1);
	AddFunction(DIV_FUNC_WORK, func, pri, idFunc);
}
void WorkRenderTaskManager::RemoveWorkFunction(TaskBase* task, int idFunc)
{
	RemoveFunction(task, DIV_FUNC_WORK, idFunc);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable)
{
	SetFunctionEnable(bEnable, DIV_FUNC_WORK);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable, int idTask)
{
	SetFunctionEnable(bEnable, idTask, DIV_FUNC_WORK);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable, int idTask, int idFunc)
{
	SetFunctionEnable(bEnable, idTask, DIV_FUNC_WORK, idFunc);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable, TaskBase* task)
{
	SetFunctionEnable(bEnable, task, DIV_FUNC_WORK);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable, TaskBase* task, int idFunc)
{
	SetFunctionEnable(bEnable, task, DIV_FUNC_WORK, idFunc);
}
void WorkRenderTaskManager::SetWorkFunctionEnable(bool bEnable, const std::type_info& info)
{
	SetFunctionEnable(bEnable, info, DIV_FUNC_WORK);
}

void WorkRenderTaskManager::CallRenderFunction()
{
	CallFunction(DIV_FUNC_RENDER);
}
void WorkRenderTaskManager::AddRenderFunction(ref_count_ptr<TaskFunction> func, int pri, int idFunc)
{
	AddFunction(DIV_FUNC_RENDER, func, pri, idFunc);
}
void WorkRenderTaskManager::RemoveRenderFunction(TaskBase* task, int idFunc)
{
	RemoveFunction(task, DIV_FUNC_RENDER, idFunc);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable)
{
	SetFunctionEnable(bEnable, DIV_FUNC_RENDER);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable, int idTask)
{
	SetFunctionEnable(bEnable, idTask, DIV_FUNC_RENDER);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable, int idTask, int idFunc)
{
	SetFunctionEnable(bEnable, idTask, DIV_FUNC_RENDER, idFunc);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable, TaskBase* task)
{
	SetFunctionEnable(bEnable, task, DIV_FUNC_RENDER);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable, TaskBase* task, int idFunc)
{
	SetFunctionEnable(bEnable, task, DIV_FUNC_RENDER, idFunc);
}
void WorkRenderTaskManager::SetRenderFunctionEnable(bool bEnable, const std::type_info& info)
{
	SetFunctionEnable(bEnable, info, DIV_FUNC_RENDER);
}
