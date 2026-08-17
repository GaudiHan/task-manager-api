#pragma once
#include <optional>
#include <vector>
#include <string>
#include "Database.h"
#include "models/Models.h"
#include "AuthService.h" // for ValidationResult

// Result wrapper distinguishing validation errors, not-found, forbidden,
// and success -- so the HTTP layer can map each to the right status code.
enum class ServiceStatus { Ok, ValidationError, NotFound, Forbidden };

template <typename T>
struct ServiceResult {
    ServiceStatus status;
    std::string error;
    T value;
};

struct TaskListResult {
    std::vector<Task> tasks;
    int total;
};

// Business/validation logic for tasks, independent of HTTP framework.
class TaskService {
public:
    explicit TaskService(Database& db) : db_(db) {}

    static const std::vector<std::string>& allowedStatuses();

    ServiceResult<Task> createTask(int64_t userId, const std::string& title,
                                    const std::string& description,
                                    const std::string& status, int priority);

    ServiceResult<TaskListResult> listTasks(int64_t userId, const std::optional<std::string>& statusFilter,
                                             int page, int limit);

    // Ensures the task exists AND belongs to userId before returning it.
    ServiceResult<Task> getTaskForUser(int64_t userId, int64_t taskId);

    ServiceResult<Task> updateTask(int64_t userId, int64_t taskId,
                                    const std::optional<std::string>& title,
                                    const std::optional<std::string>& description,
                                    const std::optional<std::string>& status,
                                    const std::optional<int>& priority);

    ServiceResult<bool> deleteTask(int64_t userId, int64_t taskId);

    static ValidationResult validateTitle(const std::string& title);
    static ValidationResult validateStatus(const std::string& status);
    static ValidationResult validatePriority(int priority);

private:
    Database& db_;
};
