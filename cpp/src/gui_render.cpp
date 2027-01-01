#include "gui_render.h"

double GUIRender::last_mouse_x = 0.0;
double GUIRender::last_mouse_y = 0.0;
float GUIRender::look_sensitivity = 1.0f;
float GUIRender::move_speed = 5.0;
bool GUIRender::last_mouse_press = false;
void(*GUIRender::shader_reload_callback)() = nullptr;
ImGuiIO* GUIRender::io = nullptr;
ImGuiContext* GUIRender::context = nullptr;
glm::vec3 GUIRender::cam_pos = glm::vec3(0.0f, 0.0f, 0.0f);
glm::mat3 GUIRender::cam_basis = glm::mat3(1.0f);
float GUIRender::delta_time = 0.0f;
double GUIRender::last_frame = 0.0f;
bool GUIRender::use_alternate_controls = false;
bool GUIRender::plane_placed = false;
bool GUIRender::plane_removed = false;
float GUIRender::plane_size = 1.0f;
float GUIRender::plane_cooldown = 0.0f;
float GUIRender::plane_cooldown_max = 0.3f;
bool GUIRender::pos_snap = false;
bool GUIRender::rot_snap = false;
bool GUIRender::last_pos_snap_press = false;
bool GUIRender::last_rot_snap_press = false;
bool GUIRender::explorer_is_open = false;
std::vector<file> GUIRender::file_display_list;
std::vector<save_record> GUIRender::record_name_list;
int GUIRender::selected_file;
int GUIRender::selected_record;
file GUIRender::current_file = {"", fs::path(), ""};
std::string GUIRender::current_record = "";
std::string GUIRender::file_err_msg = "";
std::string GUIRender::db_err_msg = "";

gui_data GUIRender::data = {
    ImVec2(.0f, .0f),
    ImVec4(0.45f, 0.55f, 0.60f, 1.00f), 
    ImVec4(0.2f, 0.2f, 0.2f, 1.0f),
    110.0f,
    glm::vec2(1.0f, 1.0f),
    false,
    true,
    false,
    glm::vec3(0.0f)
};

void GUIRender::Initialize(float mainScale, GLFWwindow* window, const char* glslVersion){
    IMGUI_CHECKVERSION();
    context = ImGui::CreateContext();
    io = &ImGui::GetIO(); (void)io;
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    

    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(mainScale);        // Bake a fixed style scale. (until we have a solution for dynamic style scaling, changing this requires resetting Style + calling this again)
    style.FontScaleDpi = mainScale;

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glslVersion);

    update_cam_basis();

    data.ui_lines = new line_list_ui();
    data.ui_lines->numLines = 0;
    file_display_list.reserve(64);
}

plane GUIRender::snapPlacePos(plane target, int& removePreviousID){
    removePreviousID = -1;
    const world_node& world = WorldStorage::getWorldTree();
    int closestId = world.closest(target.position);
    if(closestId == -1){
        if (rot_snap) {
            glm::vec3 snapSign = glm::sign(target.normal);
            target.normal = glm::abs(target.normal);
            glm::bvec3 dir = glm::greaterThanEqual(target.normal, glm::vec3(glm::max(target.normal.x, glm::max(target.normal.y, target.normal.z))));
            if (dir.x) {target.normal = glm::vec3(snapSign.x, 0.0f, 0.0f);}
            else if (dir.y) {target.normal = glm::vec3(0.0f, snapSign.y, 0.0f);}
            else {target.normal = glm::vec3(0.0f, 0.0f, snapSign.z);}
        }
        return target;
    }

    plane closest = world.elements[closestId].surface;

    float dist = glm::distance(target.position, closest.position);
    if (dist > (target.diagonal() + closest.diagonal()) * 0.5f){
        if (rot_snap) {
            glm::vec3 snapSign = glm::sign(target.normal);
            target.normal = glm::abs(target.normal);
            glm::bvec3 dir = glm::greaterThanEqual(target.normal, glm::vec3(glm::max(target.normal.x, glm::max(target.normal.y, target.normal.z))));
            if (dir.x) {target.normal = glm::vec3(snapSign.x, 0.0f, 0.0f);}
            else if (dir.y) {target.normal = glm::vec3(0.0f, snapSign.y, 0.0f);}
            else {target.normal = glm::vec3(0.0f, 0.0f, snapSign.z);}
        }
        return target;
    }

    if (dist < closest.diagonal() * 0.5f){
        removePreviousID = closestId;
        target.position = closest.position;
        if (rot_snap) {
            target.normal = closest.normal;
        }
        return target;
    }

    if (!pos_snap){
        return target;
    }

    glm::vec3 delta = (target.position - closest.position);
    glm::vec3 planeUp, planeRight;

    if (glm::abs(closest.normal.y) < 0.99f) {
        planeRight = glm::normalize(glm::cross(closest.normal, glm::vec3(0.0f, 1.0f, 0.0f)));
        planeUp = glm::cross(planeRight, closest.normal);
    } else {
        planeUp = glm::normalize(glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), closest.normal));
        planeRight = glm::cross(closest.normal, planeUp);
    }

    glm::vec2 deltaLocal = glm::vec2(glm::dot(delta, planeRight), glm::dot(delta, planeUp));
    glm::vec2 snapFactor = glm::sign(deltaLocal) * glm::vec2(glm::abs(deltaLocal.x) > closest.size * .1f, glm::abs(deltaLocal.y) > closest.size * .1f);

    if (rot_snap){
        float zAlign = glm::dot(target.normal, closest.normal);
        float xAlign = glm::dot(target.normal, planeRight);
        float yAlign = glm::dot(target.normal, planeUp);
        glm::vec3 align = glm::vec3(xAlign, yAlign, zAlign);
        glm::vec3 alignCheck = glm::abs(align);
        glm::vec3 alignSign = glm::sign(align);
        if (alignCheck.z > alignCheck.x && alignCheck.z > alignCheck.y) {target.normal = closest.normal;} 
        else if (alignCheck.x > alignCheck.y) {target.normal = planeRight * alignSign.x;}
        else {target.normal = planeUp * alignSign.y;}
    }

    glm::vec3 planeUpTarget, planeRightTarget;

    if (glm::abs(target.normal.y) < 0.99f) {
        planeRightTarget = glm::normalize(glm::cross(target.normal, glm::vec3(0.0f, 1.0f, 0.0f)));
        planeUpTarget = glm::cross(planeRightTarget, target.normal);
    } else {
        planeUpTarget = glm::normalize(glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), target.normal));
        planeRightTarget = glm::cross(target.normal, planeUpTarget);
    }

    glm::vec2 deltaLocalTarget = glm::vec2(glm::dot(delta, planeRightTarget), glm::dot(delta, planeUpTarget));
    glm::vec2 snapFactorTarget = glm::sign(deltaLocalTarget) * glm::vec2(glm::abs(deltaLocalTarget.x) > closest.size * .1f, glm::abs(deltaLocalTarget.y) > closest.size * .1f);

    target.position = closest.position;
    target.position += planeRight * closest.size * .5f * snapFactor.x;
    target.position += planeUp * closest.size * .5f * snapFactor.y;
    target.position += planeRightTarget * target.size * .5f * snapFactorTarget.x;
    target.position += planeUpTarget * target.size * .5f * snapFactorTarget.y;

    closestId = world.closest(target.position);
    if(closestId == -1){
        return target;
    }

    closest = world.elements[closestId].surface;
    dist = glm::distance(target.position, closest.position);

    if (dist < closest.diagonal() * 0.1f){
        removePreviousID = closestId;
        target.position = closest.position;
        target.normal = closest.normal;
        return target;
    }

    return target;
}

void GUIRender::UpdateInput(GLFWwindow* window){
    glfwPollEvents();
    float currentFrame = glfwGetTime();
    delta_time = currentFrame - last_frame;
    last_frame = currentFrame;

    data.windowChanged = false;
    data.cameraChanged = false;
    int windowWidth, windowHeight;
    glfwGetFramebufferSize(window, &windowWidth, &windowHeight);
    glm::vec2 newAspect = glm::vec2((float)windowWidth, (float)windowHeight);
    if(!glm::all(glm::equal(data.windowAspect, newAspect))) {
        data.windowChanged = true;
        data.windowAspect = newAspect;
    }

    RenderListGen::clearList(data.ui_lines);

    if(!io->WantCaptureMouse) {
        int mouseClickState = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT);
        if (mouseClickState == GLFW_PRESS){
            data.cameraChanged = true;
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

            static double curMouseX, curMouseY;
            glfwGetCursorPos(window, &curMouseX, &curMouseY);
            data.cameraYawPitch.x += (curMouseX - last_mouse_x) * look_sensitivity * 0.01f;
            data.cameraYawPitch.y += (curMouseY - last_mouse_y) * look_sensitivity * 0.01f;
            data.cameraYawPitch.y = glm::clamp(data.cameraYawPitch.y, -89.9f, 89.9f);
            last_mouse_press = true;

            update_cam_basis();
        } else {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            if(last_mouse_press) {
                glfwSetCursorPos(window, windowWidth * 0.5, windowHeight * 0.5);
            }
            last_mouse_press = false;
        }
        glfwGetCursorPos(window, &last_mouse_x, &last_mouse_y);
    }
    if(!io->WantCaptureKeyboard) {
        glm::vec3 moveDir;
        if (!use_alternate_controls) {
            moveDir = glm::vec3(
                (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS? 1.0f : 0.0f),
                (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS? 1.0f : 0.0f),
                (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS? 1.0f : 0.0f)
            );
        } else {
            moveDir = glm::vec3(
                (glfwGetKey(window, GLFW_KEY_G) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS? 1.0f : 0.0f),
                (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS? 1.0f : 0.0f),
                (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS? 1.0f : 0.0f)
                - (glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS? 1.0f : 0.0f)
            );
        }

        if(glm::length(moveDir) > 0.1f) {
            moveDir = glm::normalize(moveDir);
            data.cameraChanged = true;
        }

        moveDir *= move_speed * delta_time;
        cam_pos += cam_basis * moveDir;
        data.camPos = cam_pos;

        glm::vec3 camFwd = cam_basis * glm::vec3(0.0, 0.0, -1.0);

        glm::vec3 planePos = camFwd * 2.5f * plane_size + cam_pos;

        int removePreviousElementID = -1;
        plane surface = {
            planePos, plane_size,
            -camFwd, 1.0f,
            glm::vec4(1.0f)
        };

        surface = snapPlacePos(surface, removePreviousElementID);

        RenderListGen::renderPlaneWire(data.ui_lines, surface, 0.01 * plane_size);

        if (
            ((glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS && use_alternate_controls)
            || (glfwGetKey(window, GLFW_KEY_F) == GLFW_PRESS && !use_alternate_controls)
            || plane_placed) && plane_cooldown <= 0.0f
        ) {
            plane_placed = false;
            plane_cooldown = plane_cooldown_max;

            world_element element = {
                glm::vec3(data.triColour.x, data.triColour.y, data.triColour.z),
                glm::vec3(0.6f),
                surface
            };

            WorldStorage::removeElement(removePreviousElementID);
            WorldStorage::addElement(element);
        }

        if ((glfwGetKey(window, GLFW_KEY_R) || plane_removed) && plane_cooldown <= 0.0f){
            WorldStorage::removeElement(removePreviousElementID);
        }

        if (glfwGetKey(window, GLFW_KEY_C) == GLFW_PRESS && !last_rot_snap_press) {rot_snap = !rot_snap; last_rot_snap_press = true;}
        else if (glfwGetKey(window, GLFW_KEY_C) == GLFW_RELEASE) {last_rot_snap_press = false;}
        if (glfwGetKey(window, GLFW_KEY_V) == GLFW_PRESS && !last_pos_snap_press) {pos_snap = !pos_snap; last_pos_snap_press = true;}
        else if (glfwGetKey(window, GLFW_KEY_V) == GLFW_RELEASE) {last_pos_snap_press = false;}
    }

    if(plane_cooldown > 0.0f){
        plane_cooldown -= delta_time;
    }
}

void GUIRender::DrawGUI(){
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    {
        ImGui::Begin("info");
        ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io->Framerate, io->Framerate);
        ImGui::Text(
            "Camera angles (%.1f, %.1f)\n Camera pos (%.1f, %.1f, %.1f)", 
            data.cameraYawPitch.x, data.cameraYawPitch.y,
            cam_pos.x, cam_pos.y, cam_pos.z
        );
        if(ImGui::Button("Reset camera")){
            data.cameraYawPitch = {0.0f, 0.0f};
            cam_pos = glm::vec3(0.0f);
            data.camPos = cam_pos;
            update_cam_basis();
            data.cameraChanged = true;
        }
        ImGui::DragFloat("Look sensitivity", &look_sensitivity, 0.01f);
        if(ImGui::DragFloat("Fov", &data.fov, 1.0f, 30.0f, 160.0f)) {
            data.windowChanged = true;
        }
        ImGui::DragFloat("Move speed", &move_speed);
        ImGui::ColorEdit3("Background colour", (float*)&data.clearColour);

        ImGui::ColorEdit3("Triangle and plane colour", (float*)&data.triColour);

        if(ImGui::Button("Reload shaders") && shader_reload_callback != nullptr) {
            shader_reload_callback();
        }

        ImGui::DragFloat("Plane size", &plane_size, 0.01f);

        if(ImGui::Button(use_alternate_controls? "Add plane (s)" : "Add plane (e)")){
           plane_placed = true;
        }

        if (ImGui::Button("Remove plane (r)")) {plane_removed = true;}

        ImGui::DragFloat("Plane placement cooldown", &plane_cooldown_max, 0.001f);

        ImGui::Checkbox("Use alternate control scheme", &use_alternate_controls);
        ImGui::Checkbox("Snap positions (v)", &pos_snap);
        ImGui::Checkbox("Snap rotation (c)", &rot_snap);
        ImGui::Checkbox("Demo scene", &data.demoRender);

        if (ImGui::Button("Save / load")) {explorer_is_open = true; file_err_msg = "";}
        if (explorer_is_open) {open_explorer(&explorer_is_open);}

        ImGui::End();
    }
}

void GUIRender::open_explorer(bool* isOpen){
    ImGui::SetNextWindowBgAlpha(0.35f); // Transparent background
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if(ImGui::Begin("Save browser", isOpen, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)){
        if (Database::isAvailable()){
            if (ImGui::IsWindowAppearing()) {refresh_record_list();}
            ImGui::PushItemWidth(-10);
            if (ImGui::Button("Refresh")) {refresh_record_list();}
            ImGui::PopItemWidth();

            std::vector<std::string> displayNames;
            displayNames.reserve(record_name_list.size());
            float listWidth = 0.0f;
            for (const save_record& record : record_name_list) {
                std::string displayName = record.name;
                if (record.saveTime) {
                    if (const char* formattedTime = std::ctime(&record.saveTime)) {
                        displayName.append(" | ").append(formattedTime);
                        if (!displayName.empty() && displayName.back() == '\n') {
                            displayName.pop_back();
                        }
                    }
                }
                listWidth = ImMax(listWidth, ImGui::CalcTextSize(displayName.c_str()).x);
                displayNames.push_back(std::move(displayName));
            }

            std::vector<const char*> displayNamePointers;
            displayNamePointers.reserve(displayNames.size());
            for (const std::string& displayName : displayNames) {
                displayNamePointers.push_back(displayName.c_str());
            }

            if (!displayNamePointers.empty()) {
                listWidth += ImGui::GetStyle().FramePadding.x * 2.0f;
                ImGui::SetNextItemWidth(listWidth);
                if (ImGui::ListBox(
                        "##record_list",
                        &selected_record,
                        displayNamePointers.data(),
                        static_cast<int>(displayNamePointers.size()),
                        ImMin(25, static_cast<int>(displayNamePointers.size())))) {
                    selected_file = -1;
                    if (selected_record >= 0 &&
                        static_cast<size_t>(selected_record) < record_name_list.size()) {
                        current_record = record_name_list[selected_record].name;
                    }
                }
            } else {
                selected_record = -1;
                ImGui::TextUnformatted("No database saves");
            }

            if (!db_err_msg.empty()){
                ImGui::Text("%s", db_err_msg.c_str());
            }

            if (ImGui::InputText("Save name", &current_record) || ImGui::IsItemClicked()){
                selected_file = -1;
            }
            if (ImGui::Button("Load from database")){
                if (selected_record > -1){
                    WorldStorage::loadFromSaveState(Database::getSaveByName(current_record, &db_err_msg));
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Save to database")){
                if (!current_record.empty()){
                    Database::saveToDB(current_record, WorldStorage::getSaveState(), &db_err_msg);
                }
            }
        }

        if (ImGui::InputText("Filepath", &current_file.path_string) || ImGui::IsItemClicked()){
            ImGui::OpenPopup("filelist");
            selected_record = -1;
            current_file.path = fs::path(current_file.path_string);
            if (fs::exists(current_file.path)){
                refresh_file_list(current_file.path);
            } else if (current_file.path_string.empty()){
                refresh_file_list(fs::current_path());
                current_file = file{"", fs::current_path(), fs::current_path().string()};
            }
            selected_file = -1;
        }
        if (ImGui::BeginPopup("filelist", ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing)){
            if (ImGui::IsWindowAppearing()) {ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());}

            if (ImGui::Button("<-") && fs::exists(current_file.path.parent_path())){
                current_file.path_string = current_file.path.parent_path().string();
                current_file.path = current_file.path.parent_path();
                refresh_file_list(current_file.path);
            }
            if (fs::exists(current_file.path)){
                const char* displaynames[file_display_list.size()];
                for (size_t i = 0; i < file_display_list.size(); i++)
                {
                    displaynames[i] = file_display_list[i].name.c_str();
                }
                
                ImGui::ListBox("##file_list", &selected_file, displaynames, IM_COUNTOF(displaynames), ImMin(16, IM_COUNTOF(displaynames)));
                if (selected_file >= 0 &&
                    static_cast<size_t>(selected_file) < file_display_list.size()) {
                    current_file = file_display_list[selected_file];
                    if (fs::is_directory(current_file.path)) {
                        refresh_file_list(current_file.path);
                        selected_file = -1;
                    }
                }
            }
            ImGui::EndPopup();
        }

        if (!file_err_msg.empty()){
            ImGui::Text("%s", file_err_msg.c_str());
        }

        if (ImGui::Button("Load")){
            WorldStorage::loadFromSaveState(FileSerializer::loadFile(current_file.path, &file_err_msg));
        }
        ImGui::SameLine();
        if (ImGui::Button("Save")){
            FileSerializer::writeFile(current_file.path, WorldStorage::getSaveState(), &file_err_msg);
        }
    }
    ImGui::End();
}

void GUIRender::refresh_file_list(fs::path directory){
    if (!fs::exists(directory)) {return;}
    file_display_list.clear();
    file_display_list.reserve(64);
    if (!fs::is_directory(directory)){
        file_display_list.push_back(file{directory.filename().string(), directory, directory.string()});
        return;
    }

    for (const fs::directory_entry& dirFile : fs::directory_iterator(directory)){
        if (dirFile.is_directory()){
            file_display_list.push_back(file{dirFile.path().filename().string() + "/", dirFile.path(), dirFile.path().string()});
        } else {
            file_display_list.push_back(file{dirFile.path().filename().string(), dirFile.path(), dirFile.path().string()});
        }
    }
}

void GUIRender::refresh_record_list(){
    record_name_list.clear();
    record_name_list = Database::getSavesNameList(&db_err_msg);
    current_record = "";
    selected_record = -1;
}

void GUIRender::RenderGUI(){
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void GUIRender::SetShaderReloadCallback(void(*shaderReloadCallback)()){
    shader_reload_callback = shaderReloadCallback;
}

void GUIRender::CleanUp(){
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext(context);
    if (data.ui_lines != nullptr) {
        free(data.ui_lines);
        data.ui_lines = nullptr;
    }
}

glm::mat4x4 GUIRender::getViewTransform(){
    glm::mat4x4 viewMatrix = glm::mat4(glm::transpose(cam_basis));
    viewMatrix[3][3] = 1.0f;
    viewMatrix = glm::translate(viewMatrix, -cam_pos);
    return viewMatrix;
}

void GUIRender::update_cam_basis(){
    const float pitch_cos = glm::cos(glm::radians(data.cameraYawPitch.y));
            const glm::vec3 cam_fwd = glm::vec3(
                glm::sin(glm::radians(data.cameraYawPitch.x)) * pitch_cos,
                glm::sin(glm::radians(data.cameraYawPitch.y)),
                glm::cos(glm::radians(data.cameraYawPitch.x)) * pitch_cos
            );

            glm::vec3 cam_up, cam_right;
            cam_right = glm::normalize(glm::cross(cam_fwd, glm::vec3(0.0f, 1.0f, 0.0f)));
            cam_up = glm::normalize(glm::cross(cam_right, cam_fwd));
            cam_basis = glm::mat3(cam_right, cam_up, cam_fwd);
}