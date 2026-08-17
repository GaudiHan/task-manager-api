#include "TaskService.h"
#include <algorithm>

const std::vector<std::string>& TaskService::allowedStatuses() {
    static const std::vector<std::string> statuses = {"pending", "in_progress", "done"};
    return statuses;
}

ValidationResult TaskService::validateTitle(const std::string& title) {
    if (title.empty() || title.size() > 200) {
        return ValidationResult::failure("title must be between 1 and 200 characters");
    }
    return ValidationResult::success();
}

ValidationResult TaskService::validateStatus(const std::string& status) {
    const auto& allowed = allowedStatuses();
    if (std::find(allowed.begin(), allowed.end(), status) == allowed.end()) {
        return ValidationResult::failure("status must be one of: pending, in_progress, done");
    }
    return ValidationResult::success();
}

ValidationResult TaskService::validatePriority(int priority) {
    if (priority < 1 || priority > 5) {
        return ValidationResult::failure("priority must be an integer between 1 and 5");
    }
    return ValidationResult::success();
}

ServiceResult<Task> TaskService::createTask(int64_t userId, const std::string& title,
                                             const std::string& description,
                                             const std::string& status, int priority) {
    if (auto v = validateTitle(title); !v.ok) {
        return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (auto v = validateStatus(status); !v.ok) {
        return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (auto v = validatePriority(priority); !v.ok) {
        return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (description.size() > 2000) {
        return {ServiceStatus::ValidationError, "description must be at most 2000 characters", {}};
    }

    Task t = db_.createTask(userId, title, description, status, priority);
    return {ServiceStatus::Ok, "", t};
}

ServiceResult<TaskListResult> TaskService::listTasks(int64_t userId, const std::optional<std::string>& statusFilter,
                                                      int page, int limit) {
    if (page < 1) {
        return {ServiceStatus::ValidationError, "page must be >= 1", {}};
    }
    if (limit < 1 || limit > 100) {
        return {ServiceStatus::ValidationError, "limit must be between 1 and 100", {}};
    }
    if (statusFilter) {
        if (auto v = validateStatus(*statusFilter); !v.ok) {
            return {ServiceStatus::ValidationError, v.error, {}};
        }
    }

    int offset = (page - 1) * limit;
    TaskListResult result;
    result.tasks = db_.listTasks(userId, statusFilter, limit, offset);
    result.total = db_.countTasks(userId, statusFilter);
    return {ServiceStatus::Ok, "", result};
}

ServiceResult<Task> TaskService::getTaskForUser(int64_t userId, int64_t taskId) {
    auto task = db_.getTask(taskId);
    if (!task) {
        return {ServiceStatus::NotFound, "task not found", {}};
    }
    if (task->user_id != userId) {
        // Return NotFound (not Forbidden) to avoid leaking that the task
        // exists but belongs to someone else.
        return {ServiceStatus::NotFound, "task not found", {}};
    }
    return {ServiceStatus::Ok, "", *task};
}

ServiceResult<Task> TaskService::updateTask(int64_t userId, int64_t taskId,
                                             const std::optional<std::string>& title,
                                             const std::optional<std::string>& description,
                                             const std::optional<std::string>& status,
                                             const std::optional<int>& priority) {
    auto existing = getTaskForUser(userId, taskId);
    if (existing.status != ServiceStatus::Ok) {
        return existing;
    }

    if (title) {
        if (auto v = validateTitle(*title); !v.ok) return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (status) {
        if (auto v = validateStatus(*status); !v.ok) return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (priority) {
        if (auto v = validatePriority(*priority); !v.ok) return {ServiceStatus::ValidationError, v.error, {}};
    }
    if (description && description->size() > 2000) {
        return {ServiceStatus::ValidationError, "description must be at most 2000 characters", {}};
    }

    db_.updateTask(taskId, title, description, status, priority);
    auto updated = db_.getTask(taskId);
    return {ServiceStatus::Ok, "", *updated};
}

ServiceResult<bool> TaskService::deleteTask(int64_t userId, int64_t taskId) {
    auto existing = getTaskForUser(userId, taskId);
    if (existing.status != ServiceStatus::Ok) {
        return {existing.status, existing.error, false};
    }
    bool deleted = db_.deleteTask(taskId);
    return {ServiceStatus::Ok, "", deleted};
}
